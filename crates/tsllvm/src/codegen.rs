//! Lowering from the oxc AST to the `dyn` MLIR dialect (textual form).
//!
//! Scope (M1): primitives, strings, operators, `let`/`const`/`var` with TDZ,
//! control flow, top-level and nested function declarations with direct
//! calls, recursion, and `console.log`. Anything else is a compile error that
//! names the construct. Nothing is silently approximated.

use std::collections::HashMap;
use std::fmt::Write as _;

use oxc_ast::ast::*;
use oxc_semantic::Scoping;
use oxc_span::{GetSpan, Span};
use oxc_syntax::operator::{
    AssignmentOperator, BinaryOperator, LogicalOperator, UnaryOperator, UpdateOperator,
};
use oxc_syntax::scope::ScopeId;
use oxc_syntax::symbol::SymbolId;

#[derive(Debug, Clone)]
pub struct CompileError {
    pub span: Span,
    pub message: String,
}

type Result<T> = std::result::Result<T, CompileError>;

fn unsupported<T>(span: Span, what: &str) -> Result<T> {
    Err(CompileError {
        span,
        message: format!("not supported yet: {what}"),
    })
}

/// Where a symbol's value lives.
#[derive(Debug, Clone)]
enum Binding {
    /// A `dyn.local` slot in function `owner`.
    Local {
        owner: usize,
        slot: String,
        lexical: bool,
        konst: bool,
        decl_end: u32,
    },
    /// A `dyn.global` slot (script scope).
    Global {
        name: String,
        lexical: bool,
        konst: bool,
        decl_end: u32,
    },
    /// A function declaration, called directly.
    Func { symbol: String, arity: usize },
}

struct FnInfo<'a> {
    /// `None` for the script body.
    func: Option<&'a Function<'a>>,
    scope: ScopeId,
    symbol: String,
}

pub fn emit_module<'a>(program: &'a Program<'a>, scoping: &Scoping) -> Result<String> {
    let mut cx = Module {
        scoping,
        fns: Vec::new(),
        bindings: HashMap::new(),
        globals: Vec::new(),
        decl_ends: HashMap::new(),
        erased_scopes: Default::default(),
    };
    cx.collect(program)?;
    cx.emit(program)
}

struct Module<'a, 's> {
    scoping: &'s Scoping,
    fns: Vec<FnInfo<'a>>,
    bindings: HashMap<SymbolId, Binding>,
    globals: Vec<String>,
    /// End offset of each variable's declarator (after its initializer).
    decl_ends: HashMap<SymbolId, u32>,
    /// Scopes of erased declarations (TS overload signatures, `declare`).
    erased_scopes: std::collections::HashSet<ScopeId>,
}

fn sanitize(name: &str) -> String {
    name.chars()
        .map(|c| {
            if c.is_ascii_alphanumeric() || c == '_' {
                c
            } else {
                '_'
            }
        })
        .collect()
}

/// Escape bytes for an MLIR string literal.
fn mlir_str(bytes: &[u8]) -> String {
    let mut s = String::with_capacity(bytes.len() + 2);
    s.push('"');
    for &b in bytes {
        if (0x20..0x7f).contains(&b) && b != b'"' && b != b'\\' {
            s.push(b as char);
        } else {
            let _ = write!(s, "\\{b:02X}");
        }
    }
    s.push('"');
    s
}

impl<'a, 's> Module<'a, 's> {
    // ---------------------------------------------------------------------
    // Collection: functions and bindings
    // ---------------------------------------------------------------------

    fn collect(&mut self, program: &'a Program<'a>) -> Result<()> {
        let root = program.scope_id.get().expect("semantic ran");
        self.fns.push(FnInfo {
            func: None,
            scope: root,
            symbol: "tsjs_main".into(),
        });
        self.collect_stmts(&program.body, true)?;

        let fn_index: HashMap<ScopeId, usize> = self
            .fns
            .iter()
            .enumerate()
            .map(|(i, f)| (f.scope, i))
            .collect();

        for sym in self.scoping.symbol_ids() {
            let flags = self.scoping.symbol_flags(sym);
            if flags.is_function() {
                if flags.is_variable() {
                    return unsupported(
                        self.scoping.symbol_span(sym),
                        "a variable with the same name as a function declaration",
                    );
                }
                continue;
            }
            if !flags.is_variable() {
                continue;
            }
            let owner_scope = self.owner_scope(sym);
            if self.erased_scopes.contains(&owner_scope) {
                continue;
            }
            let Some(&owner) = fn_index.get(&owner_scope) else {
                return unsupported(
                    self.scoping.symbol_span(sym),
                    "bindings inside function expressions, arrows or classes",
                );
            };
            let lexical = flags.is_block_scoped() || flags.is_const_variable();
            let konst = flags.is_const_variable();
            // Unknown (e.g. parameters): u32::MAX forces a check for lexicals.
            let decl_end = self.decl_ends.get(&sym).copied().unwrap_or(u32::MAX);
            let name = sanitize(self.scoping.symbol_name(sym));
            // Only true script-scope bindings are globals (visible to other
            // functions); block-scoped bindings in the script body are locals
            // of the main function.
            let binding = if owner == 0 && self.scoping.symbol_scope_id(sym) == root {
                let g = format!("g_{name}_{}", sym.index());
                self.globals.push(g.clone());
                Binding::Global {
                    name: g,
                    lexical,
                    konst,
                    decl_end,
                }
            } else {
                let slot = format!("%s{}", sym.index());
                Binding::Local {
                    owner,
                    slot,
                    lexical,
                    konst,
                    decl_end,
                }
            };
            self.bindings.insert(sym, binding);
        }
        Ok(())
    }

    fn owner_scope(&self, sym: SymbolId) -> ScopeId {
        let mut s = self.scoping.symbol_scope_id(sym);
        loop {
            let flags = self.scoping.scope_flags(s);
            if flags.is_function() || flags.is_top() {
                return s;
            }
            match self.scoping.scope_parent_id(s) {
                Some(p) => s = p,
                None => return s,
            }
        }
    }

    /// Find function declarations. `top` is true directly in a function or script body.
    fn collect_stmts(&mut self, stmts: &'a [Statement<'a>], top: bool) -> Result<()> {
        for s in stmts {
            self.collect_stmt(s, top)?;
        }
        Ok(())
    }

    fn collect_stmt(&mut self, s: &'a Statement<'a>, top: bool) -> Result<()> {
        match s {
            Statement::FunctionDeclaration(f) => {
                if !top {
                    return unsupported(f.span, "function declarations inside blocks");
                }
                if f.declare || f.body.is_none() {
                    // TypeScript overload signatures and ambient declarations.
                    if let Some(scope) = f.scope_id.get() {
                        self.erased_scopes.insert(scope);
                    }
                    return Ok(());
                }
                if f.generator || f.r#async {
                    return unsupported(f.span, "generators and async functions");
                }
                let id = f.id.as_ref().expect("declarations are named");
                let sym = id.symbol_id.get().expect("semantic ran");
                // A later declaration of the same name replaces the earlier
                // body (FunctionDeclarationInstantiation). The earlier one is
                // still emitted, under a private name, and dropped as dead code.
                if let Some(Binding::Func { symbol, .. }) = self.bindings.get(&sym) {
                    let old = symbol.clone();
                    let dead = format!("{old}_shadowed{}", self.fns.len());
                    for f in &mut self.fns {
                        if f.symbol == old {
                            f.symbol = dead.clone();
                        }
                    }
                }
                if self.scoping.symbol_is_mutated(sym) {
                    return unsupported(f.span, "reassigning a function declaration");
                }
                if f.params.rest.is_some() {
                    return unsupported(f.params.span, "rest parameters");
                }
                let symbol = format!("tsjs_{}_{}", sanitize(&id.name), sym.index());
                self.bindings.insert(
                    sym,
                    Binding::Func {
                        symbol: symbol.clone(),
                        arity: f.params.items.len(),
                    },
                );
                self.fns.push(FnInfo {
                    func: Some(f),
                    scope: f.scope_id.get().expect("semantic ran"),
                    symbol,
                });
                if let Some(body) = &f.body {
                    self.collect_stmts(&body.statements, true)?;
                }
                Ok(())
            }
            Statement::VariableDeclaration(d) => {
                if d.declare {
                    return unsupported(d.span, "ambient (`declare`) variables");
                }
                self.collect_decl(d);
                Ok(())
            }
            Statement::BlockStatement(b) => self.collect_stmts(&b.body, false),
            Statement::IfStatement(i) => {
                self.collect_stmt(&i.consequent, false)?;
                if let Some(a) = &i.alternate {
                    self.collect_stmt(a, false)?;
                }
                Ok(())
            }
            Statement::WhileStatement(w) => self.collect_stmt(&w.body, false),
            Statement::DoWhileStatement(w) => self.collect_stmt(&w.body, false),
            Statement::ForStatement(f) => {
                if let Some(ForStatementInit::VariableDeclaration(d)) = &f.init {
                    self.collect_decl(d);
                }
                self.collect_stmt(&f.body, false)
            }
            Statement::LabeledStatement(l) => self.collect_stmt(&l.body, false),
            _ => Ok(()),
        }
    }

    fn collect_decl(&mut self, d: &VariableDeclaration<'_>) {
        for decl in &d.declarations {
            if let BindingPattern::BindingIdentifier(id) = &decl.id
                && let Some(sym) = id.symbol_id.get()
            {
                self.decl_ends.insert(sym, decl.span.end);
            }
        }
    }

    // ---------------------------------------------------------------------
    // Emission
    // ---------------------------------------------------------------------

    fn emit(&self, program: &Program<'_>) -> Result<String> {
        let mut out = String::new();
        for g in &self.globals {
            let _ = writeln!(out, "dyn.global @{g}");
        }
        for idx in 0..self.fns.len() {
            out.push_str(&self.emit_fn(idx, program)?);
        }
        Ok(out)
    }

    fn emit_fn(&self, idx: usize, program: &Program<'_>) -> Result<String> {
        let info = &self.fns[idx];
        let mut g = FnGen::new(self, idx);

        // Slots for every variable this function owns, at entry.
        let mut owned: Vec<(SymbolId, &Binding)> = self
            .bindings
            .iter()
            .filter(|(_, b)| matches!(b, Binding::Local { owner, .. } if *owner == idx))
            .map(|(s, b)| (*s, b))
            .collect();
        owned.sort_by_key(|(s, _)| s.index());
        for (_, b) in &owned {
            if let Binding::Local { slot, .. } = b {
                let _ = writeln!(g.body, "    {slot} = dyn.local");
            }
        }

        let (header, stmts, params): (String, &[Statement<'_>], Vec<SymbolId>) = match info.func {
            None => (
                format!("func.func @{}() {{\n", info.symbol),
                &program.body,
                vec![],
            ),
            Some(f) => {
                let mut params = Vec::new();
                for p in &f.params.items {
                    if p.initializer.is_some() {
                        return unsupported(p.span, "default parameter values");
                    }
                    match &p.pattern {
                        BindingPattern::BindingIdentifier(id) => {
                            params.push(id.symbol_id.get().expect("semantic ran"))
                        }
                        _ => return unsupported(p.span, "destructuring parameters"),
                    }
                }
                let args: Vec<String> = (0..params.len())
                    .map(|i| format!("%arg{i}: !dyn.value"))
                    .collect();
                let body = f.body.as_ref().map(|b| &b.statements[..]).unwrap_or(&[]);
                (
                    format!(
                        "func.func @{}({}) -> !dyn.value {{\n",
                        info.symbol,
                        args.join(", ")
                    ),
                    body,
                    params,
                )
            }
        };

        // Initial binding states: vars are undefined, lexicals are in their TDZ.
        if idx == 0 {
            for name in &self.globals {
                let sym = self
                    .bindings
                    .iter()
                    .find(|(_, b)| matches!(b, Binding::Global { name: n, .. } if n == name))
                    .map(|(_, b)| b);
                let lexical = matches!(sym, Some(Binding::Global { lexical: true, .. }));
                let r = g.val();
                g.line(format!("{r} = dyn.global_ref @{name}"));
                let v = if lexical { g.hole() } else { g.undefined() };
                g.line(format!("dyn.store {v}, {r}"));
            }
        }
        for (sym, b) in &owned {
            if let Binding::Local { slot, lexical, .. } = b {
                // With duplicate parameter names the last one wins.
                if let Some(i) = params.iter().rposition(|p| p == sym) {
                    g.line(format!("dyn.store %arg{i}, {slot}"));
                } else {
                    let v = if *lexical { g.hole() } else { g.undefined() };
                    g.line(format!("dyn.store {v}, {slot}"));
                }
            }
        }

        g.stmts(stmts)?;
        if !g.terminated {
            if idx == 0 {
                g.line("return".into());
            } else {
                let u = g.undefined();
                g.line(format!("return {u} : !dyn.value"));
            }
        }
        Ok(format!("{header}{}}}\n", g.body))
    }
}

struct LoopTarget {
    labels: Vec<String>,
    brk: String,
    cont: Option<String>,
}

struct FnGen<'m, 'a, 's> {
    m: &'m Module<'a, 's>,
    idx: usize,
    body: String,
    next_val: u32,
    next_blk: u32,
    terminated: bool,
    targets: Vec<LoopTarget>,
    pending_labels: Vec<String>,
}

impl<'m, 'a, 's> FnGen<'m, 'a, 's> {
    fn new(m: &'m Module<'a, 's>, idx: usize) -> Self {
        Self {
            m,
            idx,
            body: String::new(),
            next_val: 0,
            next_blk: 0,
            terminated: false,
            targets: Vec::new(),
            pending_labels: Vec::new(),
        }
    }

    fn val(&mut self) -> String {
        self.next_val += 1;
        format!("%v{}", self.next_val)
    }

    fn block(&mut self) -> String {
        self.next_blk += 1;
        format!("^bb{}", self.next_blk)
    }

    /// Emit an instruction. Code after a terminator goes into a fresh,
    /// unreachable block so the region stays well formed.
    fn line(&mut self, s: String) {
        if self.terminated {
            let b = self.block();
            let _ = writeln!(self.body, "  {b}:");
            self.terminated = false;
        }
        let _ = writeln!(self.body, "    {s}");
    }

    fn term(&mut self, s: String) {
        self.line(s);
        self.terminated = true;
    }

    /// Branch to `b` unless the current block already ended.
    fn jump(&mut self, b: &str) {
        if !self.terminated {
            self.term(format!("cf.br {b}"));
        }
    }

    /// Open block `b`, falling through into it from the current block.
    fn start(&mut self, b: &str) {
        if !self.terminated {
            let _ = writeln!(self.body, "    cf.br {b}");
        }
        let _ = writeln!(self.body, "  {b}:");
        self.terminated = false;
    }

    /// Start a block that receives one !dyn.value argument.
    fn start_with_arg(&mut self, b: &str) -> String {
        debug_assert!(self.terminated);
        let v = self.val();
        let _ = writeln!(self.body, "  {b}({v}: !dyn.value):");
        self.terminated = false;
        v
    }

    fn op(&mut self, text: String) -> String {
        let v = self.val();
        self.line(format!("{v} = {text}"));
        v
    }

    fn undefined(&mut self) -> String {
        self.op("dyn.undefined".into())
    }
    fn hole(&mut self) -> String {
        self.op("dyn.hole".into())
    }
    fn number(&mut self, d: f64) -> String {
        self.op(format!("dyn.number 0x{:016X}", d.to_bits()))
    }
    fn string(&mut self, bytes: &[u8]) -> String {
        self.op(format!("dyn.string {}", mlir_str(bytes)))
    }
    fn binary(&mut self, kind: &str, a: &str, b: &str) -> String {
        self.op(format!("dyn.binary \"{kind}\" {a}, {b}"))
    }
    fn unary(&mut self, kind: &str, a: &str) -> String {
        self.op(format!("dyn.unary \"{kind}\" {a}"))
    }
    fn truthy(&mut self, a: &str) -> String {
        self.op(format!("dyn.truthy {a}"))
    }
    /// Throw a built-in error. This ends the block; anything emitted after it
    /// lands in an unreachable block.
    fn throw(&mut self, kind: &str, msg: &str) {
        self.term(format!(
            "dyn.throw_error {}, {}",
            mlir_str(kind.as_bytes()),
            mlir_str(msg.as_bytes())
        ));
    }

    // ---------------------------------------------------------------------
    // Bindings
    // ---------------------------------------------------------------------

    fn resolve(&self, id: &IdentifierReference<'_>) -> Option<(SymbolId, &'m Binding)> {
        let rid = id.reference_id.get()?;
        let sym = self.m.scoping.get_reference(rid).symbol_id()?;
        self.m.bindings.get(&sym).map(|b| (sym, b))
    }

    /// The slot for a variable binding, plus (lexical, const, decl_end).
    fn slot(&mut self, b: &Binding, span: Span) -> Result<(String, bool, bool, u32)> {
        match b {
            Binding::Local {
                owner,
                slot,
                lexical,
                konst,
                decl_end,
            } => {
                if *owner != self.idx {
                    return unsupported(span, "closures (capturing an outer function's variable)");
                }
                Ok((slot.clone(), *lexical, *konst, *decl_end))
            }
            Binding::Global {
                name,
                lexical,
                konst,
                decl_end,
            } => {
                let r = self.op(format!("dyn.global_ref @{name}"));
                Ok((r, *lexical, *konst, *decl_end))
            }
            Binding::Func { .. } => unsupported(span, "functions as values"),
        }
    }

    /// Whether a TDZ check is needed. Without closures or `switch`, a use that
    /// comes textually after the declaration in the same function always runs
    /// after it.
    fn needs_tdz_check(&self, b: &Binding, use_start: u32) -> bool {
        match b {
            Binding::Local {
                lexical, decl_end, ..
            } => *lexical && use_start < *decl_end,
            // Script bindings can be read from functions called before the
            // declaration ran.
            Binding::Global { lexical, .. } => *lexical,
            Binding::Func { .. } => false,
        }
    }

    fn read_ident(&mut self, id: &IdentifierReference<'_>) -> Result<String> {
        let Some((_, b)) = self.resolve(id) else {
            return Ok(match id.name.as_str() {
                "undefined" => self.undefined(),
                "NaN" => self.number(f64::NAN),
                "Infinity" => self.number(f64::INFINITY),
                name if is_host_global(name) => {
                    return unsupported(id.span, &format!("the global `{name}`"));
                }
                name => {
                    self.throw("ReferenceError", &format!("{name} is not defined"));
                    self.undefined()
                }
            });
        };
        let (slot, _, _, _) = self.slot(b, id.span)?;
        let v = self.op(format!("dyn.load {slot}"));
        if self.needs_tdz_check(b, id.span.start) {
            return Ok(self.op(format!(
                "dyn.check_init {v}, {}",
                mlir_str(id.name.as_bytes())
            )));
        }
        Ok(v)
    }

    /// Store into an existing binding (assignment, not declaration).
    fn write_ident(&mut self, id: &IdentifierReference<'_>, value: &str) -> Result<()> {
        let Some((_, b)) = self.resolve(id) else {
            return unsupported(id.span, "assignment to an undeclared variable");
        };
        let (slot, _, konst, _) = self.slot(b, id.span)?;
        if self.needs_tdz_check(b, id.span.start) {
            let cur = self.op(format!("dyn.load {slot}"));
            self.op(format!(
                "dyn.check_init {cur}, {}",
                mlir_str(id.name.as_bytes())
            ));
        }
        if konst {
            self.throw("TypeError", "Assignment to constant variable.");
            return Ok(());
        }
        self.line(format!("dyn.store {value}, {slot}"));
        Ok(())
    }

    fn init_binding(&mut self, id: &BindingIdentifier<'_>, value: &str) -> Result<()> {
        let sym = id.symbol_id.get().expect("semantic ran");
        let b = self.m.bindings.get(&sym).expect("collected");
        let (slot, ..) = self.slot(b, id.span)?;
        self.line(format!("dyn.store {value}, {slot}"));
        Ok(())
    }

    // ---------------------------------------------------------------------
    // Statements
    // ---------------------------------------------------------------------

    fn stmts(&mut self, stmts: &[Statement<'_>]) -> Result<()> {
        // Re-entering a block puts its lexical bindings back into the TDZ.
        for s in stmts {
            if let Statement::VariableDeclaration(d) = s
                && d.kind != VariableDeclarationKind::Var
            {
                for decl in &d.declarations {
                    if let BindingPattern::BindingIdentifier(id) = &decl.id {
                        let h = self.hole();
                        self.init_binding(id, &h)?;
                    }
                }
            }
        }
        for s in stmts {
            self.stmt(s)?;
        }
        Ok(())
    }

    fn stmt(&mut self, s: &Statement<'_>) -> Result<()> {
        let labels = std::mem::take(&mut self.pending_labels);
        let is_loop = matches!(
            s,
            Statement::WhileStatement(_)
                | Statement::DoWhileStatement(_)
                | Statement::ForStatement(_)
        );
        if !labels.is_empty()
            && !is_loop
            && !matches!(
                s,
                Statement::BlockStatement(_) | Statement::LabeledStatement(_)
            )
        {
            // Any labeled statement is a `break` target (ECMA-262 14.13).
            let exit = self.block();
            self.targets.push(LoopTarget {
                labels,
                brk: exit.clone(),
                cont: None,
            });
            self.stmt(s)?;
            self.targets.pop();
            self.start(&exit);
            return Ok(());
        }
        match s {
            Statement::EmptyStatement(_) | Statement::DebuggerStatement(_) => Ok(()),
            Statement::FunctionDeclaration(_) => Ok(()), // hoisted, emitted separately
            Statement::ExpressionStatement(e) => self.expr(&e.expression).map(|_| ()),
            Statement::VariableDeclaration(d) => self.var_decl(d),
            Statement::BlockStatement(b) => {
                if labels.is_empty() {
                    return self.stmts(&b.body);
                }
                let exit = self.block();
                self.targets.push(LoopTarget {
                    labels,
                    brk: exit.clone(),
                    cont: None,
                });
                self.stmts(&b.body)?;
                self.targets.pop();
                self.start(&exit);
                Ok(())
            }
            Statement::IfStatement(i) => {
                let t = self.expr(&i.test)?;
                let c = self.truthy(&t);
                let then_b = self.block();
                let else_b = self.block();
                let join = if i.alternate.is_some() {
                    self.block()
                } else {
                    else_b.clone()
                };
                self.term(format!("cf.cond_br {c}, {then_b}, {else_b}"));
                self.start(&then_b);
                self.stmt(&i.consequent)?;
                self.jump(&join);
                if let Some(a) = &i.alternate {
                    self.start(&else_b);
                    self.stmt(a)?;
                    self.jump(&join);
                }
                self.start(&join);
                Ok(())
            }
            Statement::WhileStatement(w) => {
                let cond = self.block();
                let body = self.block();
                let exit = self.block();
                self.start(&cond);
                let t = self.expr(&w.test)?;
                let c = self.truthy(&t);
                self.term(format!("cf.cond_br {c}, {body}, {exit}"));
                self.start(&body);
                self.loop_body(labels, &exit, &cond, &w.body)?;
                self.jump(&cond);
                self.start(&exit);
                Ok(())
            }
            Statement::DoWhileStatement(w) => {
                let body = self.block();
                let cond = self.block();
                let exit = self.block();
                self.start(&body);
                self.loop_body(labels, &exit, &cond, &w.body)?;
                self.start(&cond);
                let t = self.expr(&w.test)?;
                let c = self.truthy(&t);
                self.term(format!("cf.cond_br {c}, {body}, {exit}"));
                self.start(&exit);
                Ok(())
            }
            Statement::ForStatement(f) => {
                match &f.init {
                    None => {}
                    Some(ForStatementInit::VariableDeclaration(d)) => {
                        if d.kind != VariableDeclarationKind::Var {
                            for decl in &d.declarations {
                                if let BindingPattern::BindingIdentifier(id) = &decl.id {
                                    let h = self.hole();
                                    self.init_binding(id, &h)?;
                                }
                            }
                        }
                        self.var_decl(d)?;
                    }
                    Some(init) => {
                        self.expr(init.to_expression())?;
                    }
                }
                let cond = self.block();
                let body = self.block();
                let update = self.block();
                let exit = self.block();
                self.start(&cond);
                if let Some(test) = &f.test {
                    let t = self.expr(test)?;
                    let c = self.truthy(&t);
                    self.term(format!("cf.cond_br {c}, {body}, {exit}"));
                }
                self.start(&body);
                self.loop_body(labels, &exit, &update, &f.body)?;
                self.start(&update);
                if let Some(u) = &f.update {
                    self.expr(u)?;
                }
                self.term(format!("cf.br {cond}"));
                self.start(&exit);
                Ok(())
            }
            Statement::LabeledStatement(l) => {
                let mut labels = labels;
                labels.push(l.label.name.as_str().to_string());
                self.pending_labels = labels;
                self.stmt(&l.body)
            }
            Statement::BreakStatement(b) => {
                let target = match &b.label {
                    None => self.targets.iter().rev().find(|t| t.cont.is_some()),
                    Some(l) => self
                        .targets
                        .iter()
                        .rev()
                        .find(|t| t.labels.iter().any(|x| x == l.name.as_str())),
                };
                let Some(dest) = target.map(|t| t.brk.clone()) else {
                    return unsupported(b.span, "this break target");
                };
                self.term(format!("cf.br {dest}"));
                Ok(())
            }
            Statement::ContinueStatement(c) => {
                let target = match &c.label {
                    None => self.targets.iter().rev().find(|t| t.cont.is_some()),
                    Some(l) => self
                        .targets
                        .iter()
                        .rev()
                        .find(|t| t.labels.iter().any(|x| x == l.name.as_str())),
                };
                let Some(dest) = target.and_then(|t| t.cont.clone()) else {
                    return unsupported(c.span, "this continue target");
                };
                self.term(format!("cf.br {dest}"));
                Ok(())
            }
            Statement::ReturnStatement(r) => {
                if self.idx == 0 {
                    return unsupported(r.span, "top-level return");
                }
                let v = match &r.argument {
                    Some(e) => self.expr(e)?,
                    None => self.undefined(),
                };
                self.term(format!("return {v} : !dyn.value"));
                Ok(())
            }
            other => unsupported(other.span(), statement_name(other)),
        }
    }

    fn loop_body(
        &mut self,
        labels: Vec<String>,
        exit: &str,
        cont: &str,
        body: &Statement<'_>,
    ) -> Result<()> {
        self.targets.push(LoopTarget {
            labels,
            brk: exit.into(),
            cont: Some(cont.into()),
        });
        self.stmt(body)?;
        self.targets.pop();
        Ok(())
    }

    fn var_decl(&mut self, d: &VariableDeclaration<'_>) -> Result<()> {
        if matches!(
            d.kind,
            VariableDeclarationKind::Using | VariableDeclarationKind::AwaitUsing
        ) {
            return unsupported(d.span, "`using` declarations");
        }
        for decl in &d.declarations {
            let BindingPattern::BindingIdentifier(id) = &decl.id else {
                return unsupported(decl.span, "destructuring declarations");
            };
            match &decl.init {
                Some(init) => {
                    if is_anonymous_function(init) {
                        return unsupported(init.span(), "function expressions");
                    }
                    let v = self.expr(init)?;
                    self.init_binding(id, &v)?;
                }
                None if d.kind == VariableDeclarationKind::Let => {
                    let u = self.undefined();
                    self.init_binding(id, &u)?;
                }
                None => {}
            }
        }
        Ok(())
    }

    // ---------------------------------------------------------------------
    // Expressions
    // ---------------------------------------------------------------------

    fn expr(&mut self, e: &Expression<'_>) -> Result<String> {
        match e {
            Expression::NumericLiteral(n) => Ok(self.number(n.value)),
            Expression::StringLiteral(s) => Ok(self.string(s.value.as_bytes())),
            Expression::BooleanLiteral(b) => Ok(self.op(format!("dyn.bool {}", b.value))),
            Expression::NullLiteral(_) => Ok(self.op("dyn.null".into())),
            Expression::Identifier(id) => self.read_ident(id),
            Expression::ParenthesizedExpression(p) => self.expr(&p.expression),
            Expression::TSAsExpression(t) => self.expr(&t.expression),
            Expression::TSSatisfiesExpression(t) => self.expr(&t.expression),
            Expression::TSNonNullExpression(t) => self.expr(&t.expression),
            Expression::TSTypeAssertion(t) => self.expr(&t.expression),
            Expression::TSInstantiationExpression(t) => self.expr(&t.expression),
            Expression::SequenceExpression(s) => {
                let mut last = None;
                for x in &s.expressions {
                    last = Some(self.expr(x)?);
                }
                Ok(last.expect("non-empty"))
            }
            Expression::TemplateLiteral(t) => self.template(t),
            Expression::BinaryExpression(b) => {
                let kind = match b.operator {
                    BinaryOperator::Equality => "eq",
                    BinaryOperator::Inequality => "ne",
                    BinaryOperator::StrictEquality => "seq",
                    BinaryOperator::StrictInequality => "sne",
                    BinaryOperator::LessThan => "lt",
                    BinaryOperator::LessEqualThan => "le",
                    BinaryOperator::GreaterThan => "gt",
                    BinaryOperator::GreaterEqualThan => "ge",
                    BinaryOperator::Addition => "add",
                    BinaryOperator::Subtraction => "sub",
                    BinaryOperator::Multiplication => "mul",
                    BinaryOperator::Division => "div",
                    BinaryOperator::Remainder => "mod",
                    BinaryOperator::Exponential => "exp",
                    BinaryOperator::ShiftLeft => "shl",
                    BinaryOperator::ShiftRight => "sar",
                    BinaryOperator::ShiftRightZeroFill => "shr",
                    BinaryOperator::BitwiseOR => "bitor",
                    BinaryOperator::BitwiseXOR => "bitxor",
                    BinaryOperator::BitwiseAnd => "bitand",
                    BinaryOperator::In | BinaryOperator::Instanceof => {
                        return unsupported(b.span, "`in` and `instanceof`");
                    }
                };
                let l = self.expr(&b.left)?;
                let r = self.expr(&b.right)?;
                Ok(self.binary(kind, &l, &r))
            }
            Expression::LogicalExpression(l) => {
                let lhs = self.expr(&l.left)?;
                self.short_circuit(l.operator, &lhs, |g| g.expr(&l.right))
            }
            Expression::ConditionalExpression(c) => {
                let t = self.expr(&c.test)?;
                let cond = self.truthy(&t);
                let yes = self.block();
                let no = self.block();
                let join = self.block();
                self.term(format!("cf.cond_br {cond}, {yes}, {no}"));
                self.start(&yes);
                let a = self.expr(&c.consequent)?;
                self.term(format!("cf.br {join}({a} : !dyn.value)"));
                self.start(&no);
                let b = self.expr(&c.alternate)?;
                self.term(format!("cf.br {join}({b} : !dyn.value)"));
                Ok(self.start_with_arg(&join))
            }
            Expression::UnaryExpression(u) => self.unary_expr(u),
            Expression::UpdateExpression(u) => {
                let SimpleAssignmentTarget::AssignmentTargetIdentifier(id) = &u.argument else {
                    return unsupported(u.span, "updating a property");
                };
                let old = self.read_ident(id)?;
                let old = self.unary("tonumeric", &old);
                let one = self.number(1.0);
                let kind = if u.operator == UpdateOperator::Increment {
                    "add"
                } else {
                    "sub"
                };
                let new = self.binary(kind, &old, &one);
                self.write_ident(id, &new)?;
                Ok(if u.prefix { new } else { old })
            }
            Expression::AssignmentExpression(a) => self.assign(a),
            Expression::CallExpression(c) => self.call(c),
            Expression::FunctionExpression(f) => unsupported(f.span, "function expressions"),
            Expression::ArrowFunctionExpression(f) => unsupported(f.span, "arrow functions"),
            other => unsupported(other.span(), expression_name(other)),
        }
    }

    fn short_circuit(
        &mut self,
        op: LogicalOperator,
        lhs: &str,
        rhs: impl FnOnce(&mut Self) -> Result<String>,
    ) -> Result<String> {
        let rhs_b = self.block();
        let join = self.block();
        match op {
            LogicalOperator::And => {
                let c = self.truthy(lhs);
                self.term(format!(
                    "cf.cond_br {c}, {rhs_b}, {join}({lhs} : !dyn.value)"
                ));
            }
            LogicalOperator::Or => {
                let c = self.truthy(lhs);
                self.term(format!(
                    "cf.cond_br {c}, {join}({lhs} : !dyn.value), {rhs_b}"
                ));
            }
            LogicalOperator::Coalesce => {
                let null = self.op("dyn.null".into());
                let nullish = self.binary("eq", lhs, &null);
                let c = self.truthy(&nullish);
                self.term(format!(
                    "cf.cond_br {c}, {rhs_b}, {join}({lhs} : !dyn.value)"
                ));
            }
        }
        self.start(&rhs_b);
        let r = rhs(self)?;
        self.term(format!("cf.br {join}({r} : !dyn.value)"));
        Ok(self.start_with_arg(&join))
    }

    fn template(&mut self, t: &TemplateLiteral<'_>) -> Result<String> {
        let cooked = |q: &TemplateElement<'_>| q.value.cooked.map(|c| c.as_bytes().to_vec());
        let first = cooked(&t.quasis[0]).ok_or(CompileError {
            span: t.span,
            message: "invalid escape in template".into(),
        })?;
        let mut acc = self.string(&first);
        for (i, e) in t.expressions.iter().enumerate() {
            let v = self.expr(e)?;
            let s = self.unary("tostring", &v);
            acc = self.binary("add", &acc, &s);
            let q = cooked(&t.quasis[i + 1]).unwrap_or_default();
            if !q.is_empty() {
                let qs = self.string(&q);
                acc = self.binary("add", &acc, &qs);
            }
        }
        Ok(acc)
    }

    fn unary_expr(&mut self, u: &UnaryExpression<'_>) -> Result<String> {
        if u.operator == UnaryOperator::Typeof
            && let Expression::Identifier(id) = unwrap(&u.argument)
        {
            match self.resolve(id) {
                None if is_host_global(id.name.as_str()) => {
                    return unsupported(id.span, &format!("the global `{}`", id.name.as_str()));
                }
                None if !matches!(id.name.as_str(), "undefined" | "NaN" | "Infinity") => {
                    return Ok(self.string(b"undefined"));
                }
                Some((_, Binding::Func { .. })) => return Ok(self.string(b"function")),
                _ => {}
            }
        }
        let v = self.expr(&u.argument)?;
        Ok(match u.operator {
            UnaryOperator::UnaryPlus => self.unary("plus", &v),
            UnaryOperator::UnaryNegation => self.unary("neg", &v),
            UnaryOperator::LogicalNot => self.unary("not", &v),
            UnaryOperator::BitwiseNot => self.unary("bitnot", &v),
            UnaryOperator::Typeof => self.unary("typeof", &v),
            UnaryOperator::Void => self.undefined(),
            UnaryOperator::Delete => return unsupported(u.span, "`delete`"),
        })
    }

    fn assign(&mut self, a: &AssignmentExpression<'_>) -> Result<String> {
        let AssignmentTarget::AssignmentTargetIdentifier(id) = &a.left else {
            return unsupported(a.span, "assignment to properties or patterns");
        };
        let kind = match a.operator {
            AssignmentOperator::Assign => {
                let v = self.expr(&a.right)?;
                self.write_ident(id, &v)?;
                return Ok(v);
            }
            AssignmentOperator::LogicalAnd => Some(LogicalOperator::And),
            AssignmentOperator::LogicalOr => Some(LogicalOperator::Or),
            AssignmentOperator::LogicalNullish => Some(LogicalOperator::Coalesce),
            _ => None,
        };
        if let Some(op) = kind {
            let cur = self.read_ident(id)?;
            return self.short_circuit(op, &cur, |g| {
                let v = g.expr(&a.right)?;
                g.write_ident(id, &v)?;
                Ok(v)
            });
        }
        let kind = match a.operator {
            AssignmentOperator::Addition => "add",
            AssignmentOperator::Subtraction => "sub",
            AssignmentOperator::Multiplication => "mul",
            AssignmentOperator::Division => "div",
            AssignmentOperator::Remainder => "mod",
            AssignmentOperator::Exponential => "exp",
            AssignmentOperator::ShiftLeft => "shl",
            AssignmentOperator::ShiftRight => "sar",
            AssignmentOperator::ShiftRightZeroFill => "shr",
            AssignmentOperator::BitwiseOR => "bitor",
            AssignmentOperator::BitwiseXOR => "bitxor",
            AssignmentOperator::BitwiseAnd => "bitand",
            _ => unreachable!(),
        };
        let cur = self.read_ident(id)?;
        let rhs = self.expr(&a.right)?;
        let v = self.binary(kind, &cur, &rhs);
        self.write_ident(id, &v)?;
        Ok(v)
    }

    fn call(&mut self, c: &CallExpression<'_>) -> Result<String> {
        if c.optional {
            return unsupported(c.span, "optional calls");
        }
        let mut args = Vec::with_capacity(c.arguments.len());
        let eval_args = |g: &mut Self, args: &mut Vec<String>| -> Result<()> {
            for a in &c.arguments {
                match a {
                    Argument::SpreadElement(s) => return unsupported(s.span, "spread arguments"),
                    a => args.push(g.expr(a.to_expression())?),
                }
            }
            Ok(())
        };

        // console.log / info / debug -> stdout
        let callee = unwrap(&c.callee);
        if let Expression::StaticMemberExpression(m) = callee {
            if let Expression::Identifier(obj) = unwrap(&m.object)
                && obj.name.as_str() == "console"
                && self.resolve(obj).is_none()
                && matches!(m.property.name.as_str(), "log" | "info" | "debug")
            {
                eval_args(self, &mut args)?;
                self.line(format!("dyn.print({})", args.join(", ")));
                return Ok(self.undefined());
            }
            return unsupported(c.span, "method calls");
        }

        let Expression::Identifier(id) = callee else {
            return unsupported(c.span, "calling computed values");
        };
        let Some((_, Binding::Func { symbol, arity })) = self.resolve(id) else {
            return unsupported(c.span, "calling values that are not function declarations");
        };
        let (symbol, arity) = (symbol.clone(), *arity);
        eval_args(self, &mut args)?;
        args.truncate(arity);
        while args.len() < arity {
            args.push(self.undefined());
        }
        let types = vec!["!dyn.value"; arity].join(", ");
        Ok(self.op(format!(
            "func.call @{symbol}({}) : ({types}) -> !dyn.value",
            args.join(", ")
        )))
    }
}

fn is_anonymous_function(e: &Expression<'_>) -> bool {
    matches!(
        e,
        Expression::FunctionExpression(_) | Expression::ArrowFunctionExpression(_)
    )
}

fn statement_name(s: &Statement<'_>) -> &'static str {
    match s {
        Statement::ForInStatement(_) => "for-in loops",
        Statement::ForOfStatement(_) => "for-of loops",
        Statement::SwitchStatement(_) => "switch statements",
        Statement::ThrowStatement(_) => "throw",
        Statement::TryStatement(_) => "try/catch",
        Statement::WithStatement(_) => "with",
        Statement::ClassDeclaration(_) => "classes",
        Statement::ImportDeclaration(_) | Statement::ExportNamedDeclaration(_) => "modules",
        _ => "this statement",
    }
}

fn expression_name(e: &Expression<'_>) -> &'static str {
    match e {
        Expression::ObjectExpression(_) => "object literals",
        Expression::ArrayExpression(_) => "array literals",
        Expression::BigIntLiteral(_) => "BigInt",
        Expression::RegExpLiteral(_) => "regular expressions",
        Expression::ClassExpression(_) => "classes",
        Expression::NewExpression(_) => "`new`",
        Expression::ThisExpression(_) => "`this`",
        Expression::AwaitExpression(_) => "await",
        Expression::YieldExpression(_) => "yield",
        Expression::TaggedTemplateExpression(_) => "tagged templates",
        Expression::ChainExpression(_) => "optional chaining",
        Expression::StaticMemberExpression(_)
        | Expression::ComputedMemberExpression(_)
        | Expression::PrivateFieldExpression(_) => "property access",
        _ => "this expression",
    }
}

/// Strip grouping parentheses and erased TypeScript wrappers. Grouping does
/// not apply GetValue, so `typeof (x)` and `(f)()` behave like `typeof x`
/// and `f()` (ECMA-262 13.2.9).
fn unwrap<'b, 'a>(mut e: &'b Expression<'a>) -> &'b Expression<'a> {
    loop {
        e = match e {
            Expression::ParenthesizedExpression(p) => &p.expression,
            Expression::TSAsExpression(t) => &t.expression,
            Expression::TSSatisfiesExpression(t) => &t.expression,
            Expression::TSNonNullExpression(t) => &t.expression,
            Expression::TSTypeAssertion(t) => &t.expression,
            Expression::TSInstantiationExpression(t) => &t.expression,
            _ => return e,
        };
    }
}

/// Global bindings a Node.js host provides that tsllvm doesn't implement yet.
/// An unresolved reference to one of these is a compile error rather than a
/// ReferenceError, because in Node it would resolve.
fn is_host_global(name: &str) -> bool {
    matches!(
        name,
        // ECMA-262 global object properties and intrinsics
        "globalThis" | "Object" | "Function" | "Array" | "Number" | "parseFloat" | "parseInt"
            | "Boolean" | "String" | "Symbol" | "Date" | "Promise" | "RegExp" | "Error"
            | "AggregateError" | "EvalError" | "RangeError" | "ReferenceError" | "SyntaxError"
            | "TypeError" | "URIError" | "JSON" | "Math" | "Intl" | "ArrayBuffer" | "Atomics"
            | "Uint8Array" | "Int8Array" | "Uint16Array" | "Int16Array" | "Uint32Array"
            | "Int32Array" | "Float16Array" | "Float32Array" | "Float64Array"
            | "Uint8ClampedArray" | "BigUint64Array" | "BigInt64Array" | "DataView" | "Map"
            | "BigInt" | "Set" | "WeakMap" | "WeakSet" | "Proxy" | "Reflect"
            | "FinalizationRegistry" | "WeakRef" | "decodeURI" | "decodeURIComponent"
            | "encodeURI" | "encodeURIComponent" | "escape" | "unescape" | "eval" | "isFinite"
            | "isNaN" | "Iterator" | "SharedArrayBuffer" | "DisposableStack"
            | "AsyncDisposableStack" | "SuppressedError" | "WebAssembly"
            // Node.js and web-platform globals
            | "console" | "process" | "Buffer" | "global" | "require" | "module" | "exports"
            | "__filename" | "__dirname" | "setTimeout" | "clearTimeout" | "setInterval"
            | "clearInterval" | "setImmediate" | "clearImmediate" | "queueMicrotask"
            | "structuredClone" | "fetch" | "URL" | "URLSearchParams" | "TextEncoder"
            | "TextDecoder" | "AbortController" | "AbortSignal" | "Event" | "EventTarget"
            | "performance" | "crypto" | "navigator" | "atob" | "btoa" | "Blob" | "File"
            | "FormData" | "Headers" | "Request" | "Response" | "WebSocket"
            | "BroadcastChannel" | "MessageChannel" | "MessagePort" | "MessageEvent"
            | "DOMException" | "ReadableStream" | "WritableStream" | "TransformStream"
            | "CompressionStream" | "DecompressionStream" | "CustomEvent" | "Navigator"
    )
}
