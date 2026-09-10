//! Codegen: OXC AST → LLVM IR via Inkwell.
//!
//! V0 scope (numeric core, no GC, no runtime):
//! - `let` / `const` / `var` with optional `: number` / `: boolean`
//! - `function f(a: number, b): number { ... }`, `return`
//! - arithmetic `+ - * / % **`, comparisons `< <= > >= == != === !==`,
//!   unary `- + !`, logical `&& || ??`, `++` / `--`, ternary
//! - `if / else`, `while`, C-style `for`, blocks, `break` / `continue`
//! - `console.log/warn/error/info/debug(...)` lowered to native `printf`
//!   (numbers via `%g`, string literals via `%s`)
//! - top-level statements run in `main() -> i32`
//!
//! Value model: everything is an LLVM `double`; booleans are `0.0`/`1.0`.
//! [`crate::types`] records declared vs inferred types so later versions
//! can split `i32` / `f64` / tagged-union paths without touching control flow.
//!
//! Modern-LLVM notes: opaque pointers (`Context::ptr_type`), LLVM
//! `llvm.pow.f64` intrinsic, verification, and opt-level carried on the
//! `TargetMachine` (no legacy pass manager). OXC-side pruning (type
//! erasure + unreachable-function elimination + literal folding) runs
//! before IR emission.

use std::collections::{HashMap, HashSet};

use anyhow::{anyhow, Result};
use inkwell::{
    AddressSpace, FloatPredicate,
    builder::Builder,
    context::Context,
    module::Module,
    types::BasicMetadataTypeEnum,
    values::{BasicMetadataValueEnum, BasicValueEnum, FloatValue, FunctionValue, PointerValue},
};
use oxc_ast::ast::*;
use oxc_span::SourceType;

use crate::{
    frontend::{render_diagnostics, source_type_for_path},
    types::{LangType, NumericHint, TypeNote, from_ts_annotation, infer_numeric_literal},
};
use oxc_allocator::Allocator;
use oxc_parser::Parser;

/// Optimization level for the LLVM target machine / JIT.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum OptLevel {
    None,
    Less,
    #[default]
    Default,
    Aggressive,
}

impl OptLevel {
    #[must_use]
    pub const fn to_inkwell(self) -> inkwell::OptimizationLevel {
        match self {
            Self::None => inkwell::OptimizationLevel::None,
            Self::Less => inkwell::OptimizationLevel::Less,
            Self::Default => inkwell::OptimizationLevel::Default,
            Self::Aggressive => inkwell::OptimizationLevel::Aggressive,
        }
    }
}

/// Top-level compiler driver (stateless).
#[derive(Debug, Default)]
pub struct Compiler {
    pub opt: OptLevel,
    pub explain_types: bool,
}

/// Output of [`Compiler::compile_source`].
#[derive(Debug)]
pub struct CompileOutput {
    /// LLVM IR as text.
    pub llvm_ir: String,
    /// Per-binding type decisions (for `--explain-types`).
    pub type_notes: Vec<TypeNote>,
    /// Pruning notes (erased types, eliminated functions, folded consts).
    pub prune_notes: Vec<String>,
    /// Non-fatal OXC parse diagnostics (empty on clean parse).
    pub warnings: Vec<String>,
}

impl Compiler {
    #[must_use]
    pub const fn new(opt: OptLevel, explain_types: bool) -> Self {
        Self {
            opt,
            explain_types,
        }
    }

    /// Parse `source` with OXC and lower it to LLVM IR text.
    pub fn compile_source(&self, source: &str, path: &str) -> Result<CompileOutput> {
        self.compile_inner(source, path, None)
    }

    /// Parse, lower, and directly emit an object file from the live
    /// module (no IR-text round-trip). Returns the same output plus IR.
    pub fn compile_object(
        &self,
        source: &str,
        path: &str,
        obj_path: &str,
        llvm_opt: inkwell::OptimizationLevel,
    ) -> Result<CompileOutput> {
        self.compile_inner(source, path, Some((obj_path, llvm_opt)))
    }

    fn compile_inner(
        &self,
        source: &str,
        path: &str,
        emit_obj: Option<(&str, inkwell::OptimizationLevel)>,
    ) -> Result<CompileOutput> {
        let allocator = Allocator::default();
        let source_type: SourceType = source_type_for_path(path);
        let ret = Parser::new(&allocator, source, source_type).parse();

        let warnings = if ret.diagnostics.is_empty() {
            Vec::new()
        } else {
            vec![render_diagnostics(&ret.diagnostics)]
        };
        if ret.fatal_error && ret.program.body.is_empty() {
            anyhow::bail!("parse failed:\n{}", render_diagnostics(&ret.diagnostics));
        }

        let context = Context::create();
        let mut gen = Gen {
            context: &context,
            module: context.create_module(path),
            builder: context.create_builder(),
            vars: HashMap::new(),
            functions: HashMap::new(),
            printf: None,
            type_notes: Vec::new(),
            prune_notes: Vec::new(),
            scopes: Vec::new(),
            reachable: HashSet::new(),
        };
        gen.declare_printf();
        gen.compile_program(&ret.program)?;

        if let Err(e) = gen.module.verify() {
            anyhow::bail!(
                "LLVM verification failed: {e}\nIR:\n{}",
                gen.module.print_to_string()
            );
        }

        if let Some((obj_path, llvm_opt)) = emit_obj {
            crate::optimizer::emit_object_live(&gen.module, obj_path, llvm_opt)?;
        }

        let llvm_ir = gen
            .module
            .print_to_string()
            .to_string_lossy()
            .into_owned();
        Ok(CompileOutput {
            llvm_ir,
            type_notes: gen.type_notes,
            prune_notes: gen.prune_notes,
            warnings,
        })
    }
}

// ---------------------------------------------------------------------------
// Internal generator
// ---------------------------------------------------------------------------

struct Gen<'ctx> {
    context: &'ctx Context,
    module: Module<'ctx>,
    builder: Builder<'ctx>,
    vars: HashMap<String, PointerValue<'ctx>>,
    functions: HashMap<String, FunctionValue<'ctx>>,
    printf: Option<FunctionValue<'ctx>>,
    type_notes: Vec<TypeNote>,
    prune_notes: Vec<String>,
    scopes: Vec<Vec<String>>,
    /// Functions reachable from top-level code (pruning).
    reachable: HashSet<String>,
}

impl<'ctx> Gen<'ctx> {
    fn f64_ty(&self) -> inkwell::types::FloatType<'ctx> {
        self.context.f64_type()
    }

    fn const_f64(&self, v: f64) -> FloatValue<'ctx> {
        self.f64_ty().const_float(v)
    }

    fn declare_printf(&mut self) {
        let i32_ty = self.context.i32_type();
        let ptr = self.context.ptr_type(AddressSpace::default());
        let printf_ty = i32_ty.fn_type(&[ptr.into()], true);
        let printf = self.module.add_function("printf", printf_ty, None);
        self.printf = Some(printf);
    }

    fn printf_fn(&self) -> FunctionValue<'ctx> {
        self.printf.expect("printf declared")
    }

    fn current_fn(&self) -> Result<FunctionValue<'ctx>> {
        self.builder
            .get_insert_block()
            .and_then(|b| b.get_parent())
            .ok_or_else(|| anyhow!("no active function (builder not in a block)"))
    }

    fn push_scope(&mut self) {
        self.scopes.push(Vec::new());
    }

    fn pop_scope(&mut self) {
        if let Some(names) = self.scopes.pop() {
            for n in names {
                self.vars.remove(&n);
            }
        }
    }

    fn declare_var(&mut self, name: String, ptr: PointerValue<'ctx>) {
        if let Some(scope) = self.scopes.last_mut() {
            scope.push(name.clone());
        }
        self.vars.insert(name, ptr);
    }

    // -- program ----------------------------------------------------------

    fn compile_program(&mut self, program: &Program<'_>) -> Result<()> {
        // Pass 0 (prune): collect top-level function names + call graph,
        // keep only functions reachable from top-level statements.
        let mut declared_order: Vec<String> = Vec::new();
        let mut bodies: HashMap<String, &Function<'_>> = HashMap::new();
        for stmt in program.body.iter() {
            match stmt {
                Statement::FunctionDeclaration(f) => {
                    let name = function_name(f)?;
                    declared_order.push(name.clone());
                    bodies.insert(name, f);
                }
                Statement::ExportDeclaration(e) => {
                    if let Declaration::FunctionDeclaration(f) = &e.declaration {
                        let name = function_name(f)?;
                        declared_order.push(name.clone());
                        bodies.insert(name, f);
                    }
                }
                _ => {}
            }
        }
        // Calls from top-level statements are roots.
        let mut roots: HashSet<String> = HashSet::new();
        for stmt in program.body.iter() {
            if matches!(
                stmt,
                Statement::FunctionDeclaration(_) | Statement::ExportDeclaration(_)
            ) || is_erasable(stmt)
            {
                continue;
            }
            collect_calls_stmt(stmt, &mut roots);
        }
        // Fixpoint over call graph between functions.
        let mut call_graph: HashMap<String, HashSet<String>> = HashMap::new();
        for (name, f) in bodies.iter() {
            let mut calls = HashSet::new();
            if let Some(body) = &f.body {
                for s in body.statements.iter() {
                    collect_calls_stmt(s, &mut calls);
                }
            }
            call_graph.insert(name.clone(), calls);
        }
        let mut worklist: Vec<String> = roots.iter().cloned().collect();
        self.reachable = roots.clone();
        while let Some(name) = worklist.pop() {
            if let Some(callees) = call_graph.get(&name) {
                for c in callees {
                    if bodies.contains_key(c) && self.reachable.insert(c.clone()) {
                        worklist.push(c.clone());
                    }
                }
            }
        }
        // Anything never called and not exported is pruned. Exported
        // functions are always kept (they are the future module ABI).
        let mut exported: HashSet<String> = HashSet::new();
        for stmt in program.body.iter() {
            if let Statement::ExportDeclaration(e) = stmt {
                if let Declaration::FunctionDeclaration(f) = &e.declaration {
                    exported.insert(function_name(f)?);
                }
            }
        }
        // Pass 1: declare reachable (or exported) functions.
        for name in declared_order.iter() {
            if self.reachable.contains(name) || exported.contains(name) {
                self.declare_function(bodies[name])?;
            } else {
                self.prune_notes
                    .push(format!("pruned unreachable function `{name}`"));
            }
        }
        // Pass 2: define them.
        for name in declared_order.iter() {
            if self.functions.contains_key(name) {
                self.define_function(bodies[name])?;
            }
        }

        // Pass 3: top-level statements → `main() -> i32`.
        let i32_ty = self.context.i32_type();
        let main_fn = self
            .module
            .add_function("main", i32_ty.fn_type(&[], false), None);
        let entry = self.context.append_basic_block(main_fn, "entry");
        self.builder.position_at_end(entry);
        self.push_scope();

        for stmt in program.body.iter() {
            if matches!(
                stmt,
                Statement::FunctionDeclaration(_) | Statement::ExportDeclaration(_)
            ) || is_erasable(stmt)
            {
                continue;
            }
            self.compile_statement(stmt)?;
        }

        if self.needs_terminator() {
            let zero = i32_ty.const_int(0, false);
            self.builder
                .build_return(Some(&zero))
                .map_err(|e| anyhow!("build main return: {e:?}"))?;
        }
        self.pop_scope();
        Ok(())
    }

    fn needs_terminator(&self) -> bool {
        match self.builder.get_insert_block() {
            None => false,
            Some(bb) => bb.get_terminator().is_none(),
        }
    }

    // -- functions --------------------------------------------------------

    fn declare_function(&mut self, f: &Function<'_>) -> Result<()> {
        let name = function_name(f)?;
        if self.functions.contains_key(&name) {
            return Ok(());
        }
        let f64_ty = self.f64_ty();
        let param_tys: Vec<BasicMetadataTypeEnum> =
            f.params.items.iter().map(|_| f64_ty.into()).collect();
        let fv = self
            .module
            .add_function(&name, f64_ty.fn_type(&param_tys, false), None);
        self.functions.insert(name.clone(), fv);

        for p in f.params.items.iter() {
            let pname = binding_name(&p.pattern);
            let declared = p
                .type_annotation
                .as_ref()
                .map_or(LangType::Unknown, |a| from_ts_annotation(&a.type_annotation));
            self.type_notes.push(TypeNote::new(&pname, declared, None));
        }
        let _ = name;
        Ok(())
    }

    fn define_function(&mut self, f: &Function<'_>) -> Result<()> {
        let name = function_name(f)?;
        let fv = *self
            .functions
            .get(&name)
            .ok_or_else(|| anyhow!("function `{name}` was not pre-declared"))?;

        let entry = self.context.append_basic_block(fv, "entry");
        let caller_block = self.builder.get_insert_block();
        self.builder.position_at_end(entry);

        let saved_vars = std::mem::take(&mut self.vars);
        let saved_scopes = std::mem::take(&mut self.scopes);
        self.push_scope();

        for (i, p) in f.params.items.iter().enumerate() {
            let pname = binding_name(&p.pattern);
            let alloca = self
                .builder
                .build_alloca(self.f64_ty(), &pname)
                .map_err(|e| anyhow!("alloca param {pname}: {e:?}"))?;
            let param = fv
                .get_nth_param(i as u32)
                .ok_or_else(|| anyhow!("missing param {i} for {name}"))?;
            self.builder
                .build_store(alloca, param)
                .map_err(|e| anyhow!("store param {pname}: {e:?}"))?;
            self.declare_var(pname, alloca);
        }

        let body = f
            .body
            .as_ref()
            .ok_or_else(|| anyhow!("function {name} has no body"))?;
        for stmt in body.statements.iter() {
            self.compile_statement(stmt)?;
            if !self.needs_terminator() {
                break;
            }
        }
        if self.needs_terminator() {
            let zero = self.const_f64(0.0);
            self.builder
                .build_return(Some(&zero))
                .map_err(|e| anyhow!("implicit return in {name}: {e:?}"))?;
        }

        self.pop_scope();
        self.vars = saved_vars;
        self.scopes = saved_scopes;
        if let Some(bb) = caller_block {
            self.builder.position_at_end(bb);
        }
        Ok(())
    }

    // -- statements -------------------------------------------------------

    fn compile_statement(&mut self, stmt: &Statement<'_>) -> Result<()> {
        match stmt {
            Statement::VariableDeclaration(decl) => self.compile_var_decl(decl),
            Statement::FunctionDeclaration(_) | Statement::ExportDeclaration(_) => Ok(()),
            Statement::BlockStatement(block) => {
                self.push_scope();
                for s in block.body.iter() {
                    self.compile_statement(s)?;
                    if !self.needs_terminator() {
                        break;
                    }
                }
                self.pop_scope();
                Ok(())
            }
            Statement::ExpressionStatement(es) => {
                self.compile_expression(&es.expression)?;
                Ok(())
            }
            Statement::ReturnStatement(rs) => {
                let v = match &rs.argument {
                    Some(e) => self.compile_expression(e)?,
                    None => self.const_f64(0.0),
                };
                self.builder
                    .build_return(Some(&v))
                    .map_err(|e| anyhow!("return: {e:?}"))?;
                Ok(())
            }
            Statement::IfStatement(is) => self.compile_if(is),
            Statement::WhileStatement(ws) => self.compile_while(ws),
            Statement::ForStatement(fs) => self.compile_for(fs),
            Statement::BreakStatement(_) | Statement::ContinueStatement(_) => {
                anyhow::bail!("break/continue only inside for/while")
            }
            Statement::ClassDeclaration(_)
            | Statement::SwitchStatement(_)
            | Statement::TryStatement(_)
            | Statement::ThrowStatement(_)
            | Statement::DoWhileStatement(_)
            | Statement::ForInStatement(_)
            | Statement::ForOfStatement(_)
            | Statement::LabeledStatement(_)
            | Statement::WithStatement(_) => {
                anyhow::bail!("unsupported statement in V0: {}", stmt_name(stmt))
            }
            _ if is_erasable(stmt) => Ok(()),
            _ => anyhow::bail!("unsupported statement in V0: {}", stmt_name(stmt)),
        }
    }

    fn compile_var_decl(&mut self, decl: &VariableDeclaration<'_>) -> Result<()> {
        for d in decl.declarations.iter() {
            let name = binding_name(&d.id);
            if name == "<destructuring-unsupported>" {
                anyhow::bail!("destructuring not supported in V0");
            }
            let declared = d
                .type_annotation
                .as_ref()
                .map_or(LangType::Unknown, |a| from_ts_annotation(&a.type_annotation));
            let init_v = match &d.init {
                Some(e) => self.compile_expression(e)?,
                None => self.const_f64(0.0),
            };
            let hint: Option<NumericHint> = match &d.init {
                Some(Expression::NumericLiteral(n)) => Some(infer_numeric_literal(n.value)),
                _ => None,
            };
            self.type_notes.push(TypeNote::new(&name, declared, hint));

            let alloca = self
                .builder
                .build_alloca(self.f64_ty(), &name)
                .map_err(|e| anyhow!("alloca {name}: {e:?}"))?;
            self.builder
                .build_store(alloca, init_v)
                .map_err(|e| anyhow!("store {name}: {e:?}"))?;
            self.declare_var(name, alloca);
        }
        Ok(())
    }

    fn compile_if(&mut self, is: &IfStatement<'_>) -> Result<()> {
        let parent = self.current_fn()?;
        let cond = self.truthy(&is.test, "ifcond")?;
        let then_bb = self.context.append_basic_block(parent, "then");
        let else_bb = self.context.append_basic_block(parent, "else");
        let merge_bb = self.context.append_basic_block(parent, "ifmerge");
        self.builder
            .build_conditional_branch(cond, then_bb, else_bb)
            .map_err(|e| anyhow!("if branch: {e:?}"))?;

        self.builder.position_at_end(then_bb);
        self.push_scope();
        self.compile_statement(&is.consequent)?;
        self.pop_scope();
        if self.needs_terminator() {
            self.builder
                .build_unconditional_branch(merge_bb)
                .map_err(|e| anyhow!("then→merge: {e:?}"))?;
        }

        self.builder.position_at_end(else_bb);
        if let Some(alt) = &is.alternate {
            self.push_scope();
            self.compile_statement(alt)?;
            self.pop_scope();
        }
        if self.needs_terminator() {
            self.builder
                .build_unconditional_branch(merge_bb)
                .map_err(|e| anyhow!("else→merge: {e:?}"))?;
        }

        self.builder.position_at_end(merge_bb);
        Ok(())
    }

    fn compile_while(&mut self, ws: &WhileStatement<'_>) -> Result<()> {
        let parent = self.current_fn()?;
        let cond_bb = self.context.append_basic_block(parent, "while.cond");
        let body_bb = self.context.append_basic_block(parent, "while.body");
        let end_bb = self.context.append_basic_block(parent, "while.end");

        self.builder
            .build_unconditional_branch(cond_bb)
            .map_err(|e| anyhow!("while entry: {e:?}"))?;
        self.builder.position_at_end(cond_bb);
        let cond = self.truthy(&ws.test, "whilecond")?;
        self.builder
            .build_conditional_branch(cond, body_bb, end_bb)
            .map_err(|e| anyhow!("while branch: {e:?}"))?;

        self.builder.position_at_end(body_bb);
        self.push_scope();
        let r = self.compile_loop_body(&ws.body, cond_bb, end_bb);
        self.pop_scope();
        r?;
        if self.needs_terminator() {
            self.builder
                .build_unconditional_branch(cond_bb)
                .map_err(|e| anyhow!("while backedge: {e:?}"))?;
        }

        self.builder.position_at_end(end_bb);
        Ok(())
    }

    fn compile_for(&mut self, fs: &ForStatement<'_>) -> Result<()> {
        let parent = self.current_fn()?;
        self.push_scope();

        if let Some(init) = &fs.init {
            if let ForStatementInit::VariableDeclaration(decl) = init {
                self.compile_var_decl(decl)?;
            } else if let Some(e) = init.as_expression() {
                self.compile_expression(e)?;
            }
        }

        let cond_bb = self.context.append_basic_block(parent, "for.cond");
        let body_bb = self.context.append_basic_block(parent, "for.body");
        let latch_bb = self.context.append_basic_block(parent, "for.latch");
        let end_bb = self.context.append_basic_block(parent, "for.end");

        self.builder
            .build_unconditional_branch(cond_bb)
            .map_err(|e| anyhow!("for entry: {e:?}"))?;

        self.builder.position_at_end(cond_bb);
        if let Some(test) = &fs.test {
            let cond = self.truthy(test, "forcond")?;
            self.builder
                .build_conditional_branch(cond, body_bb, end_bb)
                .map_err(|e| anyhow!("for branch: {e:?}"))?;
        } else {
            self.builder
                .build_unconditional_branch(body_bb)
                .map_err(|e| anyhow!("for branch: {e:?}"))?;
        }

        self.builder.position_at_end(body_bb);
        let r = self.compile_loop_body(&fs.body, latch_bb, end_bb);
        if r.is_err() {
            self.pop_scope();
            return r;
        }
        if self.needs_terminator() {
            self.builder
                .build_unconditional_branch(latch_bb)
                .map_err(|e| anyhow!("for body→latch: {e:?}"))?;
        }

        self.builder.position_at_end(latch_bb);
        if let Some(update) = &fs.update {
            self.compile_expression(update)?;
        }
        self.builder
            .build_unconditional_branch(cond_bb)
            .map_err(|e| anyhow!("for latch: {e:?}"))?;

        self.builder.position_at_end(end_bb);
        self.pop_scope();
        Ok(())
    }

    /// Body compiler with `break` → `break_bb`, `continue` → `cont_bb`.
    fn compile_loop_body(
        &mut self,
        stmt: &Statement<'_>,
        cont_bb: inkwell::basic_block::BasicBlock<'ctx>,
        break_bb: inkwell::basic_block::BasicBlock<'ctx>,
    ) -> Result<()> {
        match stmt {
            Statement::BreakStatement(_) => {
                self.builder
                    .build_unconditional_branch(break_bb)
                    .map_err(|e| anyhow!("break: {e:?}"))?;
                Ok(())
            }
            Statement::ContinueStatement(_) => {
                self.builder
                    .build_unconditional_branch(cont_bb)
                    .map_err(|e| anyhow!("continue: {e:?}"))?;
                Ok(())
            }
            Statement::BlockStatement(block) => {
                for s in block.body.iter() {
                    self.compile_loop_body(s, cont_bb, break_bb)?;
                    if !self.needs_terminator() {
                        break;
                    }
                }
                Ok(())
            }
            Statement::IfStatement(is) => {
                let parent = self.current_fn()?;
                let cond = self.truthy(&is.test, "ifcond")?;
                let then_bb = self.context.append_basic_block(parent, "then");
                let else_bb = self.context.append_basic_block(parent, "else");
                let merge_bb = self.context.append_basic_block(parent, "ifmerge");
                self.builder
                    .build_conditional_branch(cond, then_bb, else_bb)
                    .map_err(|e| anyhow!("if br: {e:?}"))?;
                self.builder.position_at_end(then_bb);
                self.compile_loop_body(&is.consequent, cont_bb, break_bb)?;
                if self.needs_terminator() {
                    self.builder
                        .build_unconditional_branch(merge_bb)
                        .map_err(|e| anyhow!("then merge: {e:?}"))?;
                }
                self.builder.position_at_end(else_bb);
                if let Some(alt) = &is.alternate {
                    self.compile_loop_body(alt, cont_bb, break_bb)?;
                }
                if self.needs_terminator() {
                    self.builder
                        .build_unconditional_branch(merge_bb)
                        .map_err(|e| anyhow!("else merge: {e:?}"))?;
                }
                self.builder.position_at_end(merge_bb);
                Ok(())
            }
            other => self.compile_statement(other),
        }
    }

    // -- expressions ------------------------------------------------------

    /// Lower any numeric expression to `i1` truthiness (`!= 0.0`).
    fn truthy(
        &mut self,
        expr: &Expression<'_>,
        name: &str,
    ) -> Result<inkwell::values::IntValue<'ctx>> {
        let v = self.compile_expression(expr)?;
        let zero = self.const_f64(0.0);
        self.builder
            .build_float_compare(FloatPredicate::ONE, v, zero, name)
            .map_err(|e| anyhow!("truthy: {e:?}"))
    }

    fn compile_expression(&mut self, expr: &Expression<'_>) -> Result<FloatValue<'ctx>> {
        // Literal folding (OXC-side pruning): fold pure numeric binops
        // before touching LLVM.
        if let Expression::BinaryExpression(be) = expr {
            if let Some(folded) = fold_binary(&be.left, be.operator, &be.right) {
                self.prune_notes.push(format!("folded const expr → {folded}"));
                return Ok(self.const_f64(folded));
            }
        }
        match expr {
            Expression::NumericLiteral(n) => Ok(self.const_f64(n.value)),
            Expression::BooleanLiteral(b) => Ok(self.const_f64(f64::from(u8::from(b.value)))),
            Expression::NullLiteral(_) => Ok(self.const_f64(0.0)),
            Expression::Identifier(id) => self.compile_identifier(id.name.as_str()),
            Expression::BinaryExpression(be) => self.compile_binary(be),
            Expression::LogicalExpression(le) => self.compile_logical(le),
            Expression::UnaryExpression(ue) => self.compile_unary(ue),
            Expression::ParenthesizedExpression(pe) => self.compile_expression(&pe.expression),
            Expression::AssignmentExpression(ae) => self.compile_assignment(ae),
            Expression::UpdateExpression(ue) => self.compile_update(ue),
            Expression::CallExpression(ce) => self.compile_call(ce),
            Expression::ConditionalExpression(ce) => self.compile_conditional(ce),
            Expression::StringLiteral(_)
            | Expression::TemplateLiteral(_)
            | Expression::ArrayExpression(_)
            | Expression::ObjectExpression(_) => {
                anyhow::bail!("non-numeric values only allowed as console.* args in V0")
            }
            _ => anyhow::bail!("unsupported expression in V0: {}", expr_name(expr)),
        }
    }

    fn compile_identifier(&mut self, name: &str) -> Result<FloatValue<'ctx>> {
        if name == "undefined" {
            return Ok(self.const_f64(0.0));
        }
        if name == "NaN" {
            return Ok(self.const_f64(f64::NAN));
        }
        if name == "Infinity" {
            return Ok(self.const_f64(f64::INFINITY));
        }
        let ptr = *self
            .vars
            .get(name)
            .ok_or_else(|| anyhow!("undefined variable `{name}`"))?;
        let v = self
            .builder
            .build_load(self.f64_ty(), ptr, name)
            .map_err(|e| anyhow!("load {name}: {e:?}"))?;
        match v {
            BasicValueEnum::FloatValue(f) => Ok(f),
            other => anyhow::bail!("variable {name} is not f64: {other:?}"),
        }
    }

    fn compile_binary(&mut self, be: &BinaryExpression<'_>) -> Result<FloatValue<'ctx>> {
        // `**` needs the pow intrinsic declared first (mutable borrow),
        // before touching the builder.
        if be.operator == BinaryOperator::Exponential {
            let l = self.compile_expression(&be.left)?;
            let r = self.compile_expression(&be.right)?;
            let pow = self.get_or_declare_pow()?;
            let call = self
                .builder
                .build_call(pow, &[l.into(), r.into()], "pow")
                .map_err(|e| anyhow!("pow call: {e:?}"))?;
            return match call.try_as_basic_value().basic() {
                Some(BasicValueEnum::FloatValue(f)) => Ok(f),
                other => anyhow::bail!("pow did not return f64: {other:?}"),
            };
        }
        let l = self.compile_expression(&be.left)?;
        let r = self.compile_expression(&be.right)?;
        let v: FloatValue<'ctx> = match be.operator {
            BinaryOperator::Addition => self
                .builder
                .build_float_add(l, r, "add")
                .map_err(|e| anyhow!("add: {e:?}"))?,
            BinaryOperator::Subtraction => self
                .builder
                .build_float_sub(l, r, "sub")
                .map_err(|e| anyhow!("sub: {e:?}"))?,
            BinaryOperator::Multiplication => self
                .builder
                .build_float_mul(l, r, "mul")
                .map_err(|e| anyhow!("mul: {e:?}"))?,
            BinaryOperator::Division => self
                .builder
                .build_float_div(l, r, "div")
                .map_err(|e| anyhow!("div: {e:?}"))?,
            BinaryOperator::Remainder => self
                .builder
                .build_float_rem(l, r, "rem")
                .map_err(|e| anyhow!("rem: {e:?}"))?,
            BinaryOperator::Exponential => unreachable!("handled above"),
            op @ (BinaryOperator::LessThan
            | BinaryOperator::LessEqualThan
            | BinaryOperator::GreaterThan
            | BinaryOperator::GreaterEqualThan
            | BinaryOperator::Equality
            | BinaryOperator::Inequality
            | BinaryOperator::StrictEquality
            | BinaryOperator::StrictInequality) => {
                let pred = match op {
                    BinaryOperator::LessThan => FloatPredicate::OLT,
                    BinaryOperator::LessEqualThan => FloatPredicate::OLE,
                    BinaryOperator::GreaterThan => FloatPredicate::OGT,
                    BinaryOperator::GreaterEqualThan => FloatPredicate::OGE,
                    BinaryOperator::Equality | BinaryOperator::StrictEquality => {
                        FloatPredicate::OEQ
                    }
                    _ => FloatPredicate::ONE,
                };
                let cmp = self
                    .builder
                    .build_float_compare(pred, l, r, "cmp")
                    .map_err(|e| anyhow!("cmp: {e:?}"))?;
                self.builder
                    .build_unsigned_int_to_float(cmp, self.f64_ty(), "bool2fp")
                    .map_err(|e| anyhow!("bool2fp: {e:?}"))?
            }
            _ => anyhow::bail!("unsupported binary operator in V0: {:?}", be.operator),
        };
        Ok(v)
    }

    fn compile_logical(&mut self, le: &LogicalExpression<'_>) -> Result<FloatValue<'ctx>> {
        let parent = self.current_fn()?;
        let lhs = self.compile_expression(&le.left)?;
        let zero = self.const_f64(0.0);
        let one = self.const_f64(1.0);
        let lhs_bool = self
            .builder
            .build_float_compare(FloatPredicate::ONE, lhs, zero, "lhs.truthy")
            .map_err(|e| anyhow!("logical lhs: {e:?}"))?;
        let lhs_end = self.builder.get_insert_block().expect("in block");

        let rhs_bb = self.context.append_basic_block(parent, "logic.rhs");
        let merge_bb = self.context.append_basic_block(parent, "logic.merge");

        match le.operator {
            LogicalOperator::And => {
                // falsy lhs → 0 without evaluating rhs.
                self.builder
                    .build_conditional_branch(lhs_bool, rhs_bb, merge_bb)
                    .map_err(|e| anyhow!("and br: {e:?}"))?;
                self.builder.position_at_end(rhs_bb);
                let rhs = self.compile_expression(&le.right)?;
                let rhs_bool = self
                    .builder
                    .build_float_compare(FloatPredicate::ONE, rhs, zero, "rhs.truthy")
                    .map_err(|e| anyhow!("and rhs: {e:?}"))?;
                let rhs_f = self
                    .builder
                    .build_unsigned_int_to_float(rhs_bool, self.f64_ty(), "and.f")
                    .map_err(|e| anyhow!("and cvt: {e:?}"))?;
                self.builder
                    .build_unconditional_branch(merge_bb)
                    .map_err(|e| anyhow!("and merge: {e:?}"))?;
                let rhs_end = self.builder.get_insert_block().expect("rhs end");
                self.builder.position_at_end(merge_bb);
                let phi = self
                    .builder
                    .build_phi(self.f64_ty(), "and.phi")
                    .map_err(|e| anyhow!("and phi: {e:?}"))?;
                phi.add_incoming(&[(&zero, lhs_end), (&rhs_f, rhs_end)]);
                match phi.as_basic_value() {
                    BasicValueEnum::FloatValue(f) => Ok(f),
                    other => anyhow::bail!("and phi not f64: {other:?}"),
                }
            }
            LogicalOperator::Or => {
                self.builder
                    .build_conditional_branch(lhs_bool, merge_bb, rhs_bb)
                    .map_err(|e| anyhow!("or br: {e:?}"))?;
                self.builder.position_at_end(rhs_bb);
                let rhs = self.compile_expression(&le.right)?;
                let rhs_bool = self
                    .builder
                    .build_float_compare(FloatPredicate::ONE, rhs, zero, "rhs.truthy")
                    .map_err(|e| anyhow!("or rhs: {e:?}"))?;
                let rhs_f = self
                    .builder
                    .build_unsigned_int_to_float(rhs_bool, self.f64_ty(), "or.f")
                    .map_err(|e| anyhow!("or cvt: {e:?}"))?;
                self.builder
                    .build_unconditional_branch(merge_bb)
                    .map_err(|e| anyhow!("or merge: {e:?}"))?;
                let rhs_end = self.builder.get_insert_block().expect("rhs end");
                self.builder.position_at_end(merge_bb);
                let phi = self
                    .builder
                    .build_phi(self.f64_ty(), "or.phi")
                    .map_err(|e| anyhow!("or phi: {e:?}"))?;
                phi.add_incoming(&[(&one, lhs_end), (&rhs_f, rhs_end)]);
                match phi.as_basic_value() {
                    BasicValueEnum::FloatValue(f) => Ok(f),
                    other => anyhow::bail!("or phi not f64: {other:?}"),
                }
            }
            LogicalOperator::Coalesce => {
                // V0: `??` ≡ `||` on numbers (0/NaN are nullish).
                self.builder
                    .build_conditional_branch(lhs_bool, merge_bb, rhs_bb)
                    .map_err(|e| anyhow!("?? br: {e:?}"))?;
                self.builder.position_at_end(rhs_bb);
                let rhs = self.compile_expression(&le.right)?;
                self.builder
                    .build_unconditional_branch(merge_bb)
                    .map_err(|e| anyhow!("?? merge: {e:?}"))?;
                let rhs_end = self.builder.get_insert_block().expect("rhs end");
                self.builder.position_at_end(merge_bb);
                let phi = self
                    .builder
                    .build_phi(self.f64_ty(), "coalesce.phi")
                    .map_err(|e| anyhow!("?? phi: {e:?}"))?;
                phi.add_incoming(&[(&lhs, lhs_end), (&rhs, rhs_end)]);
                match phi.as_basic_value() {
                    BasicValueEnum::FloatValue(f) => Ok(f),
                    other => anyhow::bail!("?? phi not f64: {other:?}"),
                }
            }
        }
    }

    fn compile_unary(&mut self, ue: &UnaryExpression<'_>) -> Result<FloatValue<'ctx>> {
        let v = self.compile_expression(&ue.argument)?;
        match ue.operator {
            UnaryOperator::UnaryNegation => self
                .builder
                .build_float_neg(v, "neg")
                .map_err(|e| anyhow!("neg: {e:?}")),
            UnaryOperator::UnaryPlus => Ok(v),
            UnaryOperator::LogicalNot => {
                let zero = self.const_f64(0.0);
                let cmp = self
                    .builder
                    .build_float_compare(FloatPredicate::OEQ, v, zero, "not.cmp")
                    .map_err(|e| anyhow!("!: {e:?}"))?;
                self.builder
                    .build_unsigned_int_to_float(cmp, self.f64_ty(), "not.f")
                    .map_err(|e| anyhow!("! cvt: {e:?}"))
            }
            _ => anyhow::bail!("unsupported unary operator in V0: {:?}", ue.operator),
        }
    }

    fn compile_assignment(&mut self, ae: &AssignmentExpression<'_>) -> Result<FloatValue<'ctx>> {
        let target_name = match &ae.left {
            AssignmentTarget::AssignmentTargetIdentifier(id) => id.name.as_str().to_string(),
            _ => anyhow::bail!("only plain identifier assignment supported in V0"),
        };
        let rhs = self.compile_expression(&ae.right)?;
        let ptr = *self
            .vars
            .get(&target_name)
            .ok_or_else(|| anyhow!("assignment to undefined variable `{target_name}`"))?;
        let new_v = match ae.operator {
            AssignmentOperator::Assign => rhs,
            AssignmentOperator::Addition => {
                let cur = self.load_var(&target_name, ptr)?;
                self.builder
                    .build_float_add(cur, rhs, "addassign")
                    .map_err(|e| anyhow!("+=: {e:?}"))?
            }
            AssignmentOperator::Subtraction => {
                let cur = self.load_var(&target_name, ptr)?;
                self.builder
                    .build_float_sub(cur, rhs, "subassign")
                    .map_err(|e| anyhow!("-=: {e:?}"))?
            }
            AssignmentOperator::Multiplication => {
                let cur = self.load_var(&target_name, ptr)?;
                self.builder
                    .build_float_mul(cur, rhs, "mulassign")
                    .map_err(|e| anyhow!("*=: {e:?}"))?
            }
            AssignmentOperator::Division => {
                let cur = self.load_var(&target_name, ptr)?;
                self.builder
                    .build_float_div(cur, rhs, "divassign")
                    .map_err(|e| anyhow!("/=: {e:?}"))?
            }
            AssignmentOperator::Remainder => {
                let cur = self.load_var(&target_name, ptr)?;
                self.builder
                    .build_float_rem(cur, rhs, "remassign")
                    .map_err(|e| anyhow!("%=: {e:?}"))?
            }
            _ => anyhow::bail!("unsupported assignment operator in V0: {:?}", ae.operator),
        };
        self.builder
            .build_store(ptr, new_v)
            .map_err(|e| anyhow!("store {target_name}: {e:?}"))?;
        Ok(new_v)
    }

    fn load_var(&mut self, name: &str, ptr: PointerValue<'ctx>) -> Result<FloatValue<'ctx>> {
        let v = self
            .builder
            .build_load(self.f64_ty(), ptr, name)
            .map_err(|e| anyhow!("load {name}: {e:?}"))?;
        match v {
            BasicValueEnum::FloatValue(f) => Ok(f),
            other => anyhow::bail!("{name} is not f64: {other:?}"),
        }
    }

    fn compile_update(&mut self, ue: &UpdateExpression<'_>) -> Result<FloatValue<'ctx>> {
        let target_name = match &ue.argument {
            SimpleAssignmentTarget::AssignmentTargetIdentifier(id) => {
                id.name.as_str().to_string()
            }
            _ => anyhow::bail!("only identifier ++/-- supported in V0"),
        };
        let ptr = *self
            .vars
            .get(&target_name)
            .ok_or_else(|| anyhow!("update of undefined variable `{target_name}`"))?;
        let cur = self.load_var(&target_name, ptr)?;
        let one = self.const_f64(1.0);
        let next = match ue.operator {
            UpdateOperator::Increment => self
                .builder
                .build_float_add(cur, one, "inc")
                .map_err(|e| anyhow!("++: {e:?}"))?,
            UpdateOperator::Decrement => self
                .builder
                .build_float_sub(cur, one, "dec")
                .map_err(|e| anyhow!("--: {e:?}"))?,
        };
        self.builder
            .build_store(ptr, next)
            .map_err(|e| anyhow!("store {target_name}: {e:?}"))?;
        if ue.prefix { Ok(next) } else { Ok(cur) }
    }

    fn compile_conditional(&mut self, ce: &ConditionalExpression<'_>) -> Result<FloatValue<'ctx>> {
        let parent = self.current_fn()?;
        let cond = self.truthy(&ce.test, "tern.cond")?;
        let then_bb = self.context.append_basic_block(parent, "tern.then");
        let else_bb = self.context.append_basic_block(parent, "tern.else");
        let merge_bb = self.context.append_basic_block(parent, "tern.merge");
        self.builder
            .build_conditional_branch(cond, then_bb, else_bb)
            .map_err(|e| anyhow!("ternary br: {e:?}"))?;
        self.builder.position_at_end(then_bb);
        let then_v = self.compile_expression(&ce.consequent)?;
        self.builder
            .build_unconditional_branch(merge_bb)
            .map_err(|e| anyhow!("tern then: {e:?}"))?;
        let then_end = self.builder.get_insert_block().expect("then end");
        self.builder.position_at_end(else_bb);
        let else_v = self.compile_expression(&ce.alternate)?;
        self.builder
            .build_unconditional_branch(merge_bb)
            .map_err(|e| anyhow!("tern else: {e:?}"))?;
        let else_end = self.builder.get_insert_block().expect("else end");
        self.builder.position_at_end(merge_bb);
        let phi = self
            .builder
            .build_phi(self.f64_ty(), "tern.phi")
            .map_err(|e| anyhow!("tern phi: {e:?}"))?;
        phi.add_incoming(&[(&then_v, then_end), (&else_v, else_end)]);
        match phi.as_basic_value() {
            BasicValueEnum::FloatValue(f) => Ok(f),
            other => anyhow::bail!("ternary phi not f64: {other:?}"),
        }
    }

    fn compile_call(&mut self, ce: &CallExpression<'_>) -> Result<FloatValue<'ctx>> {
        // console.* → native printf wrappers.
        if let Expression::StaticMemberExpression(sm) = &ce.callee {
            if let Expression::Identifier(obj) = &sm.object {
                if obj.name.as_str() == "console" {
                    return self.compile_console(sm.property.name.as_str(), ce);
                }
            }
        }
        // print(...) bare alias for console.log.
        if let Expression::Identifier(id) = &ce.callee {
            if id.name.as_str() == "print" {
                return self.compile_console("log", ce);
            }
        }
        let callee_name = match &ce.callee {
            Expression::Identifier(id) => id.name.as_str().to_string(),
            _ => anyhow::bail!("only f(...) and console.*(...) calls supported in V0"),
        };
        let fv = *self
            .functions
            .get(&callee_name)
            .ok_or_else(|| anyhow!("call to undefined function `{callee_name}`"))?;
        if ce.arguments.len() != fv.count_params() as usize {
            anyhow::bail!(
                "arity mismatch calling `{callee_name}`: expected {}, got {}",
                fv.count_params(),
                ce.arguments.len()
            );
        }
        let mut args: Vec<BasicMetadataValueEnum> = Vec::new();
        for a in ce.arguments.iter() {
            let e = argument_to_expression(a)?;
            let v = self.compile_expression(e)?;
            args.push(v.into());
        }
        let call = self
            .builder
            .build_call(fv, &args, "call")
            .map_err(|e| anyhow!("call {callee_name}: {e:?}"))?;
        match call.try_as_basic_value().basic() {
            Some(BasicValueEnum::FloatValue(f)) => Ok(f),
            other => anyhow::bail!("function {callee_name} did not return f64: {other:?}"),
        }
    }

    /// `console.log / warn / error / info / debug` → `printf`.
    /// Numbers/booleans print with `%g`; string literals with `%s`.
    /// Non-literal numerics compile to `double` and print with `%g`.
    fn compile_console(&mut self, method: &str, ce: &CallExpression<'_>) -> Result<FloatValue<'ctx>> {
        let prefix = match method {
            "log" => "",
            "info" => "[info] ",
            "warn" => "[warn] ",
            "error" => "[error] ",
            "debug" => "[debug] ",
            _ => anyhow::bail!("unsupported console.{method} in V0 (log/warn/error/info/debug)"),
        };
        let printf = self.printf_fn();
        if ce.arguments.is_empty() {
            let fmt = self
                .builder
                .build_global_string_ptr(format!("{prefix}\n").as_str(), "fmt.nl")
                .map_err(|e| anyhow!("fmt: {e:?}"))?;
            self.builder
                .build_call(printf, &[fmt.as_pointer_value().into()], "log")
                .map_err(|e| anyhow!("printf: {e:?}"))?;
            return Ok(self.const_f64(0.0));
        }
        for (i, a) in ce.arguments.iter().enumerate() {
            let e = argument_to_expression(a)?;
            let last = i + 1 == ce.arguments.len();
            let suffix = if last { "\n" } else { " " };
            // String literals go through %s directly (no f64 round-trip).
            if let Expression::StringLiteral(s) = e {
                let fmt = self
                    .builder
                    .build_global_string_ptr(format!("{prefix}%s{suffix}").as_str(), "fmt.str")
                    .map_err(|e| anyhow!("fmt: {e:?}"))?;
                let val = self
                    .builder
                    .build_global_string_ptr(s.value.as_str(), "str.arg")
                    .map_err(|e| anyhow!("str: {e:?}"))?;
                self.builder
                    .build_call(
                        printf,
                        &[fmt.as_pointer_value().into(), val.as_pointer_value().into()],
                        "log.str",
                    )
                    .map_err(|e| anyhow!("printf: {e:?}"))?;
                continue;
            }
            let v = self.compile_expression(e)?;
            let fmt = self
                .builder
                .build_global_string_ptr(format!("{prefix}%g{suffix}").as_str(), "fmt.num")
                .map_err(|e| anyhow!("fmt: {e:?}"))?;
            self.builder
                .build_call(
                    printf,
                    &[fmt.as_pointer_value().into(), v.into()],
                    "log.num",
                )
                .map_err(|e| anyhow!("printf: {e:?}"))?;
        }
        Ok(self.const_f64(0.0))
    }

    fn get_or_declare_pow(&mut self) -> Result<FunctionValue<'ctx>> {
        if let Some(f) = self.module.get_function("llvm.pow.f64") {
            return Ok(f);
        }
        let f64_ty = self.f64_ty();
        Ok(self.module.add_function(
            "llvm.pow.f64",
            f64_ty.fn_type(&[f64_ty.into(), f64_ty.into()], false),
            None,
        ))
    }
}

// ---------------------------------------------------------------------------
// AST helpers (LLVM-free, unit-testable)
// ---------------------------------------------------------------------------

fn function_name(f: &Function<'_>) -> Result<String> {
    f.id.as_ref()
        .map_or_else(
            || anyhow::bail!("anonymous functions not supported in V0"),
            |id| Ok(id.name.as_str().to_string()),
        )
}

fn binding_name(pat: &BindingPattern<'_>) -> String {
    match pat {
        BindingPattern::BindingIdentifier(id) => id.name.as_str().to_string(),
        BindingPattern::AssignmentPattern(p) => binding_name(&p.left),
        _ => "<destructuring-unsupported>".to_string(),
    }
}

/// Type-only / module-structure statements erased before codegen (pruning).
fn is_erasable(s: &Statement<'_>) -> bool {
    matches!(
        s,
        Statement::TSTypeAliasDeclaration(_)
            | Statement::TSInterfaceDeclaration(_)
            | Statement::TSEnumDeclaration(_)
            | Statement::TSExternalModuleDeclaration(_)
            | Statement::TSNamespaceDeclaration(_)
            | Statement::TSGlobalDeclaration(_)
            | Statement::TSImportEqualsDeclaration(_)
            | Statement::ImportDeclaration(_)
            | Statement::ExportAllDeclaration(_)
            | Statement::ExportDefaultDeclaration(_)
            | Statement::ExportNamedDeclaration(_)
            | Statement::ExportFromDeclaration(_)
            | Statement::TSExportAssignment(_)
            | Statement::TSNamespaceExportDeclaration(_)
            | Statement::DebuggerStatement(_)
            | Statement::EmptyStatement(_)
    )
}

fn argument_to_expression<'a, 'b>(arg: &'a Argument<'b>) -> Result<&'a Expression<'b>> {
    arg.as_expression()
        .ok_or_else(|| anyhow!("spread args not supported in V0"))
}

/// OXC-side constant folding for pure numeric binary ops.
fn fold_binary(l: &Expression<'_>, op: BinaryOperator, r: &Expression<'_>) -> Option<f64> {
    let lv = as_number(l)?;
    let rv = as_number(r)?;
    match op {
        BinaryOperator::Addition => Some(lv + rv),
        BinaryOperator::Subtraction => Some(lv - rv),
        BinaryOperator::Multiplication => Some(lv * rv),
        BinaryOperator::Division => Some(lv / rv),
        BinaryOperator::Remainder => Some(lv % rv),
        BinaryOperator::Exponential => Some(lv.powf(rv)),
        BinaryOperator::LessThan => Some(f64::from(u8::from(lv < rv))),
        BinaryOperator::LessEqualThan => Some(f64::from(u8::from(lv <= rv))),
        BinaryOperator::GreaterThan => Some(f64::from(u8::from(lv > rv))),
        BinaryOperator::GreaterEqualThan => Some(f64::from(u8::from(lv >= rv))),
        BinaryOperator::Equality | BinaryOperator::StrictEquality => {
            Some(f64::from(u8::from(lv == rv)))
        }
        BinaryOperator::Inequality | BinaryOperator::StrictInequality => {
            Some(f64::from(u8::from(lv != rv)))
        }
        _ => None,
    }
}

fn as_number(e: &Expression<'_>) -> Option<f64> {
    match e {
        Expression::NumericLiteral(n) => Some(n.value),
        Expression::BooleanLiteral(b) => Some(f64::from(u8::from(b.value))),
        Expression::ParenthesizedExpression(p) => as_number(&p.expression),
        _ => None,
    }
}

/// Collect direct `f(...)` callee names (for reachability pruning).
fn collect_calls_expr(e: &Expression<'_>, out: &mut HashSet<String>) {
    match e {
        Expression::CallExpression(ce) => {
            if let Expression::Identifier(id) = &ce.callee {
                out.insert(id.name.as_str().to_string());
            }
            for a in ce.arguments.iter() {
                if let Some(ae) = a.as_expression() {
                    collect_calls_expr(ae, out);
                }
            }
            if let Expression::StaticMemberExpression(_) = &ce.callee {
                // console.* — not a user function.
            }
        }
        Expression::BinaryExpression(be) => {
            collect_calls_expr(&be.left, out);
            collect_calls_expr(&be.right, out);
        }
        Expression::LogicalExpression(le) => {
            collect_calls_expr(&le.left, out);
            collect_calls_expr(&le.right, out);
        }
        Expression::UnaryExpression(ue) => collect_calls_expr(&ue.argument, out),
        Expression::ConditionalExpression(ce) => {
            collect_calls_expr(&ce.test, out);
            collect_calls_expr(&ce.consequent, out);
            collect_calls_expr(&ce.alternate, out);
        }
        Expression::AssignmentExpression(ae) => collect_calls_expr(&ae.right, out),
        Expression::UpdateExpression(_) | Expression::Identifier(_) => {}
        Expression::ParenthesizedExpression(pe) => collect_calls_expr(&pe.expression, out),
        _ => {}
    }
}

fn collect_calls_stmt(s: &Statement<'_>, out: &mut HashSet<String>) {
    match s {
        Statement::ExpressionStatement(es) => collect_calls_expr(&es.expression, out),
        Statement::VariableDeclaration(d) => {
            for v in d.declarations.iter() {
                if let Some(init) = &v.init {
                    collect_calls_expr(init, out);
                }
            }
        }
        Statement::ReturnStatement(rs) => {
            if let Some(a) = &rs.argument {
                collect_calls_expr(a, out);
            }
        }
        Statement::IfStatement(is) => {
            collect_calls_expr(&is.test, out);
            collect_calls_stmt(&is.consequent, out);
            if let Some(a) = &is.alternate {
                collect_calls_stmt(a, out);
            }
        }
        Statement::WhileStatement(w) => {
            collect_calls_expr(&w.test, out);
            collect_calls_stmt(&w.body, out);
        }
        Statement::ForStatement(f) => {
            if let Some(init) = &f.init {
                if let Some(e) = init.as_expression() {
                    collect_calls_expr(e, out);
                } else if let ForStatementInit::VariableDeclaration(d) = init {
                    for v in d.declarations.iter() {
                        if let Some(i) = &v.init {
                            collect_calls_expr(i, out);
                        }
                    }
                }
            }
            if let Some(t) = &f.test {
                collect_calls_expr(t, out);
            }
            if let Some(u) = &f.update {
                collect_calls_expr(u, out);
            }
            collect_calls_stmt(&f.body, out);
        }
        Statement::BlockStatement(b) => {
            for s in b.body.iter() {
                collect_calls_stmt(s, out);
            }
        }
        _ => {}
    }
}

fn stmt_name(s: &Statement<'_>) -> &'static str {
    match s {
        Statement::VariableDeclaration(_) => "VariableDeclaration",
        Statement::FunctionDeclaration(_) => "FunctionDeclaration",
        Statement::BlockStatement(_) => "BlockStatement",
        Statement::ExpressionStatement(_) => "ExpressionStatement",
        Statement::ReturnStatement(_) => "ReturnStatement",
        Statement::IfStatement(_) => "IfStatement",
        Statement::WhileStatement(_) => "WhileStatement",
        Statement::ForStatement(_) => "ForStatement",
        Statement::ClassDeclaration(_) => "ClassDeclaration",
        Statement::SwitchStatement(_) => "SwitchStatement",
        Statement::TryStatement(_) => "TryStatement",
        _ => "other",
    }
}

fn expr_name(e: &Expression<'_>) -> &'static str {
    match e {
        Expression::NumericLiteral(_) => "NumericLiteral",
        Expression::BooleanLiteral(_) => "BooleanLiteral",
        Expression::Identifier(_) => "Identifier",
        Expression::BinaryExpression(_) => "BinaryExpression",
        Expression::CallExpression(_) => "CallExpression",
        _ => "other",
    }
}
