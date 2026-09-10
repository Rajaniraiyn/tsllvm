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
    attributes::{Attribute, AttributeLoc},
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

    pub(crate) fn compile_inner(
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
            shapes: Vec::new(),
            classes: HashMap::new(),
            this_ptr: None,
            this_shape: None,
            generators: HashSet::new(),
            generator_layouts: HashMap::new(),
            gen_shapes: HashMap::new(),
            state_mode: None,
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

pub(crate) struct Gen<'ctx> {
    pub(crate) context: &'ctx Context,
    pub(crate) module: Module<'ctx>,
    pub(crate) builder: Builder<'ctx>,
    pub(crate) vars: HashMap<String, VarSlot<'ctx>>,
    pub(crate) functions: HashMap<String, FunctionValue<'ctx>>,
    pub(crate) printf: Option<FunctionValue<'ctx>>,
    pub(crate) type_notes: Vec<TypeNote>,
    pub(crate) prune_notes: Vec<String>,
    pub(crate) scopes: Vec<Vec<String>>,
    /// Functions reachable from top-level code (pruning).
    pub(crate) reachable: HashSet<String>,
    /// Sealed object/class shapes (fixed field offsets).
    pub(crate) shapes: Vec<shape::Shape>,
    /// Declared classes by name.
    pub(crate) classes: HashMap<String, class::ClassInfo>,
    /// Active `this` inside method bodies (ptr + class shape).
    pub(crate) this_ptr: Option<PointerValue<'ctx>>,
    pub(crate) this_shape: Option<u32>,
    /// Generator function names (calls build state; bodies don't run).
    pub(crate) generators: HashSet<String>,
    /// Owned generator layouts (no AST lifetimes needed at call sites).
    pub(crate) generator_layouts: HashMap<String, GeneratorLayout>,
    /// Generator value/next shapes by name.
    pub(crate) gen_shapes: HashMap<String, u32>,
    /// Active generator-state mode inside resume functions.
    pub(crate) state_mode: Option<StateMode<'ctx>>,
}

/// Owned layout of one generator's state struct.
#[derive(Debug, Clone)]
pub(crate) struct GeneratorLayout {
    /// (name, kind) for params then locals, in order.
    pub(crate) fields: Vec<(String, ValKind)>,
    /// Name → field index (0-based over `fields`).
    pub(crate) index: HashMap<String, u32>,
    /// Parameter names in order (arity + call-site stores).
    pub(crate) params: Vec<String>,
}

/// Generator-state lowering mode: locals live in heap state fields.
#[derive(Debug, Clone)]
pub(crate) struct StateMode<'ctx> {
    pub(crate) struct_ty: inkwell::types::StructType<'ctx>,
    pub(crate) state: PointerValue<'ctx>,
    pub(crate) layout: GeneratorLayout,
}

/// A lowered value: a numeric `double`, a heap `number[]` reference,
/// or a heap object/class instance (pointer + sealed shape id).
///
/// This is the representation-selection core: proved numbers stay in
/// native `double`s (Rust/Swift value semantics — never aliased, never
/// collected), while dynamic-size data lives behind checked pointers.
#[derive(Debug, Clone, Copy)]
pub(crate) enum Val<'ctx> {
    Num(FloatValue<'ctx>),
    Arr(PointerValue<'ctx>),
    Obj { ptr: PointerValue<'ctx>, shape: u32 },
}

/// Storage kind of a variable slot.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) enum ValKind {
    Num,
    Arr,
    Obj,
}

/// A variable slot: stack address + what it holds.
#[derive(Debug, Clone, Copy)]
pub(crate) struct VarSlot<'ctx> {
    pub(crate) ptr: PointerValue<'ctx>,
    pub(crate) kind: ValKind,
    /// Shape id for object slots (sealed layout travels with the binding).
    pub(crate) shape: Option<u32>,
}

/// Require a numeric value (clear error at the boundary, never silent).
/// Free function (not a method) so it composes with `&mut` lowering
/// calls without borrow conflicts.
pub(crate) fn expect_num<'ctx>(v: Val<'ctx>, ctx: &str) -> Result<FloatValue<'ctx>> {
    match v {
        Val::Num(f) => Ok(f),
        Val::Arr(_) => anyhow::bail!("{ctx}: expected number, found number[]"),
        Val::Obj { .. } => anyhow::bail!("{ctx}: expected number, found object"),
    }
}

impl<'ctx> Gen<'ctx> {
    pub(crate) fn f64_ty(&self) -> inkwell::types::FloatType<'ctx> {
        self.context.f64_type()
    }

    pub(crate) fn const_f64(&self, v: f64) -> FloatValue<'ctx> {
        self.f64_ty().const_float(v)
    }

    pub(crate) fn declare_printf(&mut self) {
        let i32_ty = self.context.i32_type();
        let ptr = self.context.ptr_type(AddressSpace::default());
        let printf_ty = i32_ty.fn_type(&[ptr.into()], true);
        let printf = self.module.add_function("printf", printf_ty, None);
        self.printf = Some(printf);
    }

    pub(crate) fn printf_fn(&self) -> FunctionValue<'ctx> {
        self.printf.expect("printf declared")
    }

    pub(crate) fn current_fn(&self) -> Result<FunctionValue<'ctx>> {
        self.builder
            .get_insert_block()
            .and_then(|b| b.get_parent())
            .ok_or_else(|| anyhow!("no active function (builder not in a block)"))
    }

    pub(crate) fn push_scope(&mut self) {
        self.scopes.push(Vec::new());
    }

    pub(crate) fn pop_scope(&mut self) {
        if let Some(names) = self.scopes.pop() {
            for n in names {
                self.vars.remove(&n);
            }
        }
    }

    pub(crate) fn declare_var(&mut self, name: String, slot: VarSlot<'ctx>) {
        if let Some(scope) = self.scopes.last_mut() {
            scope.push(name.clone());
        }
        self.vars.insert(name, slot);
    }

    pub(crate) fn num_slot(ptr: PointerValue<'ctx>) -> VarSlot<'ctx> {
        VarSlot { ptr, kind: ValKind::Num, shape: None }
    }

    pub(crate) fn ref_slot(ptr: PointerValue<'ctx>, kind: ValKind, shape: Option<u32>) -> VarSlot<'ctx> {
        VarSlot { ptr, kind, shape }
    }

    /// JS truthiness as `double`: numbers as-is; arrays and objects are
    /// truthy (`[]`/`{}` are truthy in JS — preserved with no heap read).
    pub(crate) fn to_number(&self, v: Val<'ctx>) -> FloatValue<'ctx> {
        match v {
            Val::Num(f) => f,
            Val::Arr(_) | Val::Obj { .. } => self.const_f64(1.0),
        }
    }

    /// Allocate in the function's entry block (Rust/Go escape-analysis
    /// lesson: non-escaping locals live on the stack, and entry-block
    /// allocas let LLVM `mem2reg` promote them to SSA registers).
    pub(crate) fn alloca_entry(&self, name: &str) -> Result<PointerValue<'ctx>> {
        let cur = self
            .builder
            .get_insert_block()
            .ok_or_else(|| anyhow!("alloca with no insert block"))?;
        let func = cur
            .get_parent()
            .ok_or_else(|| anyhow!("alloca outside a function"))?;
        let entry = func
            .get_first_basic_block()
            .ok_or_else(|| anyhow!("function has no entry block"))?;
        match entry.get_first_instruction() {
            Some(inst) => self.builder.position_before(&inst),
            None => self.builder.position_at_end(entry),
        }
        let ptr = self
            .builder
            .build_alloca(self.f64_ty(), name)
            .map_err(|e| anyhow!("alloca {name}: {e:?}"))?;
        self.builder.position_at_end(cur);
        Ok(ptr)
    }

    /// Pointer-slot variant of [`Gen::alloca_entry`] (for `number[]`
    /// variable slots, which hold struct pointers, not doubles).
    pub(crate) fn alloca_ptr_entry(&self, name: &str) -> Result<PointerValue<'ctx>> {
        let cur = self
            .builder
            .get_insert_block()
            .ok_or_else(|| anyhow!("alloca with no insert block"))?;
        let func = cur
            .get_parent()
            .ok_or_else(|| anyhow!("alloca outside a function"))?;
        let entry = func
            .get_first_basic_block()
            .ok_or_else(|| anyhow!("function has no entry block"))?;
        match entry.get_first_instruction() {
            Some(inst) => self.builder.position_before(&inst),
            None => self.builder.position_at_end(entry),
        }
        let ptr = self
            .builder
            .build_alloca(
                self.context.ptr_type(AddressSpace::default()),
                name,
            )
            .map_err(|e| anyhow!("alloca {name}: {e:?}"))?;
        self.builder.position_at_end(cur);
        Ok(ptr)
    }

    /// Mark a defined function `nounwind`: the numeric core cannot
    /// unwind (no exceptions, no trapping float ops), which unblocks
    /// LICM / inlining across call sites.
    pub(crate) fn mark_nounwind(&self, fv: FunctionValue<'ctx>) {
        let kind = Attribute::get_named_enum_kind_id("nounwind");
        let attr = self.context.create_enum_attribute(kind, 0);
        fv.add_attribute(AttributeLoc::Function, attr);
    }

    // -- program ----------------------------------------------------------

    pub(crate) fn compile_program(&mut self, program: &Program<'_>) -> Result<()> {
        // Pass 0 (prune): collect top-level function names + call graph,
        // keep only functions reachable from top-level statements.
        let mut declared_order: Vec<String> = Vec::new();
        let mut bodies: HashMap<String, &Function<'_>> = HashMap::new();
        let mut gen_order: Vec<String> = Vec::new();
        let mut gen_bodies: HashMap<String, &Function<'_>> = HashMap::new();
        let mut class_order: Vec<String> = Vec::new();
        let mut class_asts: HashMap<String, &Class<'_>> = HashMap::new();
        for stmt in program.body.iter() {
            match stmt {
                Statement::FunctionDeclaration(f) => {
                    if f.r#async {
                        anyhow::bail!("async functions need async support (planned after imports)");
                    }
                    if f.generator {
                        let name = function_name(f)?;
                        gen_order.push(name.clone());
                        gen_bodies.insert(name, f);
                    } else {
                        let name = function_name(f)?;
                        declared_order.push(name.clone());
                        bodies.insert(name, f);
                    }
                }
                Statement::ClassDeclaration(c) => {
                    let name = class::class_name(c)?;
                    class_order.push(name.clone());
                    class_asts.insert(name, c);
                }
                Statement::ExportDeclaration(e) => {
                    match &e.declaration {
                        Declaration::FunctionDeclaration(f) => {
                            if f.r#async {
                                anyhow::bail!("async functions need async support (planned after imports)");
                            }
                            if f.generator {
                                let name = function_name(f)?;
                                gen_order.push(name.clone());
                                gen_bodies.insert(name, f);
                            } else {
                                let name = function_name(f)?;
                                declared_order.push(name.clone());
                                bodies.insert(name, f);
                            }
                        }
                        Declaration::ClassDeclaration(c) => {
                            let name = class::class_name(c)?;
                            class_order.push(name.clone());
                            class_asts.insert(name, c);
                        }
                        _ => {}
                    }
                }
                _ => {}
            }
        }
        // Classes register sealed shapes up front (needed by `new` anywhere).
        let class_refs: Vec<&Class<'_>> =
            class_order.iter().map(|n| class_asts[n.as_str()]).collect();
        class::collect(self, &class_refs)?;
        // Calls from top-level statements are roots.
        let mut roots: HashSet<String> = HashSet::new();
        for stmt in program.body.iter() {
            if matches!(
                stmt,
                Statement::FunctionDeclaration(_)
                    | Statement::ClassDeclaration(_)
                    | Statement::ExportDeclaration(_)
            ) || is_erasable(stmt)
            {
                continue;
            }
            collect_calls_stmt(stmt, &mut roots);
        }
        // Method bodies + field initializers are roots too.
        for c in class_refs.iter() {
            class::collect_calls(c, &mut roots);
        }
        // Generator bodies are roots too (resume calls them indirectly).
        for f in gen_bodies.values() {
            if let Some(body) = &f.body {
                for s in body.statements.iter() {
                    collect_calls_stmt(s, &mut roots);
                }
            }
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
        // Generator resume functions are always declared (lazy entry).
        for name in gen_order.iter() {
            generator::declare(self, name, gen_bodies[name])?;
        }
        // Classes are always declared (explicit type declarations).
        for name in class_order.iter() {
            class::declare(self, name, class_asts[name.as_str()])?;
        }
        // Pass 2: define them.
        for name in declared_order.iter() {
            if self.functions.contains_key(name) {
                self.define_function(bodies[name])?;
            }
        }
        for name in gen_order.iter() {
            generator::define(self, name, gen_bodies[name])?;
        }
        for name in class_order.iter() {
            class::define(self, name, class_asts[name.as_str()])?;
        }

        // Pass 3: top-level statements → `main() -> i32`.
        let i32_ty = self.context.i32_type();
        let main_fn = self
            .module
            .add_function("main", i32_ty.fn_type(&[], false), None);
        self.mark_nounwind(main_fn);
        let entry = self.context.append_basic_block(main_fn, "entry");
        self.builder.position_at_end(entry);
        self.push_scope();

        for stmt in program.body.iter() {
            if matches!(
                stmt,
                Statement::FunctionDeclaration(_)
                    | Statement::ClassDeclaration(_)
                    | Statement::ExportDeclaration(_)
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

    pub(crate) fn needs_terminator(&self) -> bool {
        match self.builder.get_insert_block() {
            None => false,
            Some(bb) => bb.get_terminator().is_none(),
        }
    }

    // -- functions --------------------------------------------------------

    pub(crate) fn declare_function(&mut self, f: &Function<'_>) -> Result<()> {
        let name = function_name(f)?;
        if self.generators.contains(&name) {
            anyhow::bail!("`{name}` defined as both function and generator");
        }
        if self.functions.contains_key(&name) {
            return Ok(());
        }
        let f64_ty = self.f64_ty();
        let param_tys: Vec<BasicMetadataTypeEnum> =
            f.params.items.iter().map(|_| f64_ty.into()).collect();
        let fv = self
            .module
            .add_function(&name, f64_ty.fn_type(&param_tys, false), None);
        self.mark_nounwind(fv);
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

    pub(crate) fn define_function(&mut self, f: &Function<'_>) -> Result<()> {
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
            let alloca = self.alloca_entry(&pname)?;
            let param = fv
                .get_nth_param(i as u32)
                .ok_or_else(|| anyhow!("missing param {i} for {name}"))?;
            self.builder
                .build_store(alloca, param)
                .map_err(|e| anyhow!("store param {pname}: {e:?}"))?;
            self.declare_var(pname, Self::num_slot(alloca));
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
}

pub(crate) mod array;
pub(crate) mod class;
pub(crate) mod collections;
pub(crate) mod expr;
pub(crate) mod fold;
pub(crate) mod generator;
pub(crate) mod heap;
pub(crate) mod object;
pub(crate) mod shape;
pub(crate) mod stmt;

pub(crate) use fold::*;
