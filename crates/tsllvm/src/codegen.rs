//! Lowering from the oxc AST to the `dyn` MLIR dialect (textual form).
//!
use std::collections::HashMap;
use std::fmt::Write as _;
use std::path::Path;

use oxc_ast::ast::*;
use oxc_semantic::Scoping;
use oxc_span::{GetSpan, Span};
use oxc_syntax::operator::{
    AssignmentOperator, BinaryOperator, LogicalOperator, UnaryOperator, UpdateOperator,
};
use oxc_syntax::symbol::SymbolId;

mod annex_b;
pub(crate) use annex_b::normalize_if_functions;
mod arguments;
mod arrays;
mod async_functions;
pub(crate) mod async_modules;
mod bigint;
mod binary_loops;
mod bindings;
mod builtin_modules;
#[cfg(any(feature = "backend", test))]
pub(crate) mod c_exports;
mod calls;
mod classes;
mod closures;
mod commonjs;
mod commonjs_cache;
mod commonjs_interop;
mod commonjs_json;
mod commonjs_prelink;
mod commonjs_resolve;
mod console_format;
mod direct_calls;
mod direct_eval;
mod disposal;
mod dynamic_calls;
mod dynamic_import;
use classes::{ClassContext, Classes, PropertyReference};
pub(crate) mod eval_script;
mod eval_variables;
mod exceptions;
mod ffi;
mod generator_fusion;
mod generators;
mod guards;
mod hinted_entries;
mod intl;
mod intl_collator;
mod intl_date;
mod intl_digits;
mod intl_display;
mod intl_list;
mod intl_locale;
mod intl_locale_compare;
mod intl_number;
mod intl_plural;
mod intl_private;
pub(crate) mod intl_prototypes;
mod intl_relative;
mod intl_segmenter;
pub(crate) mod intrinsics;
mod iterators;
mod json;
mod locations;
mod modules;
mod namespaces;
mod objects;
mod optional_chain;
mod pattern_diagnostics;
mod patterns;
mod private_async;
mod private_properties;
mod process;
mod regexp;
mod source_arguments;
mod static_conditions;
mod static_eval;
mod switch;
mod tagged_templates;
mod test262;
mod text;
mod throw_sites;
mod type_hints;

use crate::hints::Hints;
use crate::modules::Linked;
use closures::{Closures, FnInfo, FunctionNode};
use eval_variables::Fallback;
use exceptions::{Completion, ErrorFlow, Fact, Finally, Flow};
use locations::{Location, Locations};
pub(crate) use modules::GraphEmitter;
use pattern_diagnostics::PatternOrigin;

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

/// Where a symbol's value lives in its owning activation.
enum Binding {
    Local {
        owner: usize,
        lexical: bool,
        konst: bool,
        decl_end: u32,
    },
    Global {
        name: String,
        lexical: bool,
        konst: bool,
        decl_end: u32,
    },
    ClassName {
        owner: usize,
    },
    SelfName {
        owner: usize,
    },
}

impl Binding {
    fn owner(&self) -> Option<usize> {
        match self {
            Self::Local { owner, .. } | Self::SelfName { owner } | Self::ClassName { owner } => {
                Some(*owner)
            }
            Self::Global { .. } => None,
        }
    }
}

pub fn emit_module<'a>(program: &'a Program<'a>, scoping: &Scoping) -> Result<String> {
    emit_module_with_hints(
        program,
        scoping,
        Hints::Off,
        Path::new("<input>"),
        false,
        None,
        None,
    )
}

pub(crate) fn emit_module_with_hints<'a, 's>(
    program: &'a Program<'a>,
    scoping: &'s Scoping,
    hints: Hints,
    path: &Path,
    test262_host: bool,
    commonjs_path: Option<&Path>,
    entry_path: Option<&'s Path>,
) -> Result<String> {
    let legacy = annex_b::prepare(program, scoping);
    let locations = Locations::new(path, program.source_text);
    let mut module = closures::analyze(program, scoping, None, legacy.as_ref(), locations)?;
    module.hints = hints;
    module.entry_path = entry_path;
    module.test262_host = test262_host;
    module.test262_script_globals = test262_host && module.uses_test262_eval(program);
    module.throw_display_path = commonjs_path.map(|path| path.display().to_string());
    module.emit(program)
}

struct Module<'a, 's> {
    scoping: &'s Scoping,
    source: &'a str,
    throw_display_path: Option<String>,
    program_span: Span,
    locations: Locations,
    entry_path: Option<&'s Path>,
    initializers: HashMap<SymbolId, dynamic_calls::Initializer<'a>>,
    // The dynamic call guard checks the actual value of each borrowed candidate.
    dynamic_sources: HashMap<SymbolId, dynamic_calls::Candidate>,
    commonjs_goal: bool,
    fns: Vec<FnInfo<'a>>,
    bindings: HashMap<SymbolId, Binding>,
    closures: Closures,
    hints: Hints,
    test262_host: bool,
    test262_script_globals: bool,
    linked: Option<&'s Linked<'s>>,
    function_base: usize,
    script_goal: bool,
    has_dynamic_constructor: bool,
    has_eval: bool,
    observes_primitive_prototypes: bool,
    observes_intl_global: bool,
    private_number_formatters: intl_private::PrivateFormatters,
    private_properties: private_properties::PrivateProperties,
    globals_used_by_functions: std::collections::HashSet<SymbolId>,
    direct_eval_sites: HashMap<u32, direct_eval::DirectSite>,
    eval_variables: eval_variables::EvalVariables,
    eval_entry: Option<eval_script::EvalEntry>,
    dynamic_scope: Option<static_eval::DynamicScope>,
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

impl FnInfo<'_> {
    fn length(&self) -> usize {
        self.node.params().map_or(0, |p| {
            p.items
                .iter()
                .take_while(|p| p.initializer.is_none())
                .count()
        })
    }
}

impl Module<'_, '_> {
    fn constant_initializer(&self, symbol: SymbolId) -> Option<&Expression<'_>> {
        if self.scoping.symbol_flags(symbol).is_const_variable() {
            self.initializers.get(&symbol)?.expression()
        } else {
            None
        }
    }

    fn symbol(&self, id: &IdentifierReference<'_>) -> Option<SymbolId> {
        if let Some(&name) = self.closures.classes.names.get(&id.span.start) {
            return Some(name);
        }
        self.scoping
            .get_reference(id.reference_id.get()?)
            .symbol_id()
    }

    fn is_strict(&self, idx: usize) -> bool {
        self.scoping
            .scope_flags(self.fns[idx].scope)
            .is_strict_mode()
    }

    fn capture_type(&self, sym: SymbolId) -> &'static str {
        if self.closures.cells.contains(&sym) {
            "!dyn.ref"
        } else {
            "!dyn.value"
        }
    }

    fn arities(&self) -> impl Iterator<Item = usize> + '_ {
        self.fns
            .iter()
            .map(|f| f.node.params().map_or(0, |p| p.items.len()))
    }

    fn emit_globals(&self, out: &mut String, flow: &mut ErrorFlow) {
        let mut globals: Vec<_> = self
            .bindings
            .iter()
            .filter_map(|(&sym, binding)| match binding {
                Binding::Global { name, lexical, .. }
                    if !self.is_realm_variable(sym) && !self.host_lexical(sym) =>
                {
                    Some((sym, name, *lexical))
                }
                _ => None,
            })
            .collect();
        globals.sort_unstable_by_key(|(sym, _, _)| sym.index());
        for (sym, name, lexical) in globals {
            let initial = if lexical { " {lexical}" } else { "" };
            self.locations
                .at(self.scoping.symbol_span(sym))
                .op(out, format_args!("dyn.global @{name}{initial}"));
            if !lexical && !self.closures.declarations.contains_key(&sym) {
                flow.seed(Flow::Global(name.clone()), Fact::Primitive);
            }
        }
    }

    fn emit(&self, program: &Program<'_>) -> Result<String> {
        let observes_realm =
            self.test262_host || intrinsics::observes_realm(program, self.scoping, |_| false);
        let mut out = String::new();
        let mut flow = ErrorFlow::new(self.arities().collect());
        if !self.test262_host
            && let Some(out) = self.emit_private_async_entry(program, &mut flow)?
        {
            flow.validate().map_err(|(_, error)| error)?;
            return Ok(out);
        }
        self.emit_globals(&mut out, &mut flow);
        for idx in 0..self.fns.len() {
            out.push_str(&self.emit_fn(idx, program, &mut flow, observes_realm)?);
        }
        if self.test262_host {
            out.push_str("func.func @tsjs_main() {\n");
            test262::emit_host_start(&mut out, &flow);
            out.push_str("    func.call @tsjs_test262_main() : () -> ()\n    return\n}\n");
        }
        out.push_str(&flow.dynamic_functions);
        flow.regexps.emit(&mut out);
        flow.validate().map_err(|(_, error)| error)?;
        Ok(out)
    }

    fn emit_fn(
        &self,
        idx: usize,
        program: &Program<'_>,
        flow: &mut ErrorFlow,
        observes_realm: bool,
    ) -> Result<String> {
        let info = &self.fns[idx];
        if idx != 0
            && flow.discard_function(
                self.function_base + idx,
                self.function_base + info.parent,
                info,
            )
        {
            return Ok(String::new());
        }
        let mut g = FnGen::new(self, idx, flow);
        let formals = info.node.params();
        let direct = (idx == 0)
            .then(|| self.eval_entry.as_ref()?.direct.as_ref())
            .flatten();
        g.observes_realm = observes_realm;
        let mut params = Vec::new();
        if let Some(formals) = formals {
            for p in &formals.items {
                if p.accessibility.is_some() || p.readonly || p.r#override {
                    return unsupported(p.span, "TypeScript constructor parameter properties");
                }
            }
            if patterns::simple_parameters(formals) {
                for p in &formals.items {
                    let BindingPattern::BindingIdentifier(id) = &p.pattern else {
                        unreachable!()
                    };
                    params.push((id.symbol_id.get().expect("semantic ran"), id.span));
                }
            }
        }
        let arg_count = formals.map_or(0, |p| p.items.len());
        let commonjs = self.is_commonjs();
        let direct_literal = self.is_direct_literal(idx);
        let takes_self =
            direct.is_none() && !direct_literal && (info.uses_self() || (commonjs && idx != 0));
        let takes_new_target =
            idx != 0 && direct.is_none() && info.class.new_target && !info.lexical_function();
        let takes_receiver = info.takes_receiver();
        let sloppy_receiver = takes_receiver && !self.is_strict(idx);
        let sloppy_wrapper = commonjs && idx == 0 && info.uses_this && !self.is_strict(idx);
        let mut signature = Vec::new();
        if let Some(direct) = direct {
            direct.signature(info, &mut signature);
            for (index, symbol) in direct.bindings.iter().enumerate() {
                g.locals.insert(*symbol, format!("%eval_slot{index}"));
            }
        }
        if takes_self {
            signature.push("%self: !dyn.value".into());
        }
        if direct_literal {
            signature.extend(
                info.captures
                    .iter()
                    .enumerate()
                    .map(|(i, &sym)| format!("%capture{i}: {}", self.capture_type(sym))),
            );
        }
        if takes_receiver {
            signature.push(
                if sloppy_receiver {
                    "%receiver_raw: !dyn.value"
                } else {
                    "%receiver: !dyn.value {dyn.realm_receiver}"
                }
                .into(),
            );
        }
        if commonjs && idx == 0 {
            signature.extend([
                "%wrapper: !dyn.value".into(),
                if sloppy_wrapper {
                    "%receiver_raw: !dyn.value"
                } else {
                    "%receiver: !dyn.value"
                }
                .into(),
            ]);
        }
        if takes_new_target {
            signature.push("%new_target: !dyn.value".into());
        }
        let field_initializer = matches!(info.node, FunctionNode::Field(_));
        if field_initializer {
            signature.push("%field_key: !dyn.value".into());
        }
        // Calls pass ordinary values after evaluating each argument's completion.
        signature.extend((0..arg_count).map(|i| format!("%arg{i}: !dyn.value {{dyn.ordinary}}")));
        if info.takes_argument_vector(self.scoping) {
            signature.extend(["%args: !dyn.args".into(), "%argc: i64".into()]);
        }
        let is_main = idx == 0 && self.linked.is_none() && self.eval_entry.is_none();
        let result = if is_main { "" } else { " -> !dyn.value" };
        let symbol = if is_main && self.test262_host {
            "tsjs_test262_main"
        } else {
            &info.symbol
        };
        let visibility = if direct_literal { "private " } else { "" };
        let linkage = if idx != 0 {
            " attributes {dyn.closed}"
        } else {
            ""
        };
        let header = format!(
            "func.func {visibility}@{symbol}({}){result}{linkage} {{\n",
            signature.join(", ")
        );

        let number_entry = g.emit_hinted_number_entry(&params);
        let drives_dispatcher = is_main
            && (self.has_dynamic_constructor
                || self.has_eval
                || async_functions::needs_dispatcher(program, self.scoping));
        if drives_dispatcher {
            g.line("dyn.async.install".into());
            if let Some(entry) = self.entry_path {
                process::emit_entry(&mut g.body, entry);
            }
        }
        if (info.is_async() && !info.is_generator()) || self.async_module_body(idx) {
            g.async_start();
        }
        if sloppy_receiver || sloppy_wrapper {
            g.line("%receiver = dyn.realm.sloppy_receiver %receiver_raw".into());
        }
        if idx == 0 && direct.is_none() && info.class.new_target {
            g.line("%new_target = dyn.undefined".into());
        }
        if idx == 0
            && self.linked.is_none()
            && info.uses_this
            && self
                .eval_entry
                .as_ref()
                .is_none_or(|entry| entry.direct.is_none())
        {
            let op = if program.source_type.is_commonjs() {
                "dyn.object.new"
            } else if program.source_type.is_script() {
                "dyn.realm.global"
            } else {
                "dyn.undefined"
            };
            g.line(format!("%receiver = {op}"));
        }

        for (i, &sym) in info.captures.iter().enumerate() {
            let capture = if direct_literal {
                format!("%capture{i}")
            } else {
                g.op(g.capture_op(i, self.capture_type(sym)))
            };
            g.locals.insert(sym, capture);
        }
        if info.captures_this() {
            let i = info.captures.len();
            let (variable, ty) = if self.receiver_is_cell(idx) {
                ("%lexthis", "!dyn.ref")
            } else {
                ("%receiver", "!dyn.value")
            };
            g.line(format!("{variable} = {}", g.capture_op(i, ty)));
        }
        if commonjs && idx != 0 {
            let i = info.captures.len() + usize::from(info.captures_this());
            g.line(format!("%wrapper = {}", g.capture_op(i, "!dyn.value")));
        }
        if idx == 0 && !commonjs && self.linked.is_some() && info.uses_this {
            g.line("%receiver = dyn.undefined".into());
        }
        if info.captures_arguments() {
            let i = info.captures.len() + usize::from(info.captures_this()) + usize::from(commonjs);
            g.arguments = Some(g.op(g.capture_op(i, "!dyn.ref")));
        }
        if let Some(sym) = info.self_name {
            g.locals.insert(sym, "%self".into());
            g.flow
                .seed(g.binding_flow(sym), Fact::Function(g.function_id(idx)));
        }

        g.emit_class_context();

        // Stack slots can be reused across block entries. Escaping lexical
        // bindings instead receive a fresh cell whenever their scope opens.
        let mut owned: Vec<_> = self
            .bindings
            .iter()
            .filter(|(_, b)| matches!(b, Binding::Local { owner, .. } if *owner == idx))
            .collect();
        owned.sort_by_key(|(sym, _)| sym.index());
        for (&sym, b) in owned {
            if g.locals.contains_key(&sym) {
                continue;
            }
            let Binding::Local { lexical, .. } = b else {
                unreachable!()
            };
            if !self.closures.cells.contains(&sym) {
                let slot = g.op("dyn.local".into());
                g.locals.insert(sym, slot);
            } else if !lexical {
                let u = if self.eval_variables.owned.contains(&sym) {
                    g.hole()
                } else {
                    g.undefined()
                };
                g.open_cell(sym, &u);
            }
            // With duplicate parameter names the last one wins.
            if let Some(i) = params.iter().rposition(|&(param, _)| param == sym) {
                let hint = g.hint_attr(params[i].1);
                let slot = &g.locals[&sym];
                g.line(format!("dyn.store %arg{i}, {slot}{hint}"));
                g.flow
                    .connect(Flow::Argument(g.function_id(idx), i), g.binding_flow(sym));
            } else if commonjs
                && idx == 0
                && self.scoping.symbol_scope_id(sym) == self.scoping.root_scope_id()
                && commonjs::PARAMS.contains(&self.scoping.symbol_name(sym))
            {
                let value = g.wrapper_get(self.scoping.symbol_name(sym));
                g.store_binding(sym, &value);
            } else if !lexical && !self.closures.declarations.contains_key(&sym) {
                g.flow.seed(g.binding_flow(sym), Fact::Primitive);
            }
        }

        if info.owns_arguments() {
            g.initialize_arguments(&params);
        }
        if let Some(formals) = formals.filter(|p| !patterns::simple_parameters(p)) {
            g.initialize_parameters(formals)?;
            for &sym in &info.separate_parameters {
                let value = g.load_binding(sym);
                g.open_cell(sym, &value);
            }
        }

        if info.is_generator() {
            g.generator_start();
        }
        match info.node {
            FunctionNode::Script if self.eval_entry.is_some() => g.eval_body(program)?,
            FunctionNode::Script if self.exposes_script_bindings() => {
                g.global_script_body(&program.body)?;
            }
            FunctionNode::Script if self.linked.is_some() => g.linked_body(&program.body)?,
            FunctionNode::Script => g.function_body(&program.body)?,
            FunctionNode::StaticBlock(block) => g.function_body(&block.body)?,
            FunctionNode::Field(field) => {
                let expression = field.value.as_ref().expect("initializer");
                let value = g.field_initializer(expression)?;
                g.complete(Completion::Return, Some(&value));
            }
            FunctionNode::Ordinary(f) => g.function_body(&f.body.as_ref().unwrap().statements)?,
            FunctionNode::Arrow(f) => match &f.body {
                ArrowFunctionBody::FunctionBody(b) => g.function_body(&b.statements)?,
                body => {
                    let v = g.expr(body.to_expression())?;
                    g.complete(Completion::Return, Some(&v));
                }
            },
        }
        if !g.terminated {
            if is_main {
                if drives_dispatcher {
                    g.line(format!(
                        "dyn.async.drain {}",
                        program.source_type.is_module()
                    ));
                }
                g.term("return".into());
            } else {
                let u = g.undefined();
                g.complete(Completion::Return, Some(&u));
            }
        }
        g.emit_exception_exit();
        let mut output = format!("{header}{}", g.body);
        g.location().op(&mut output, "}");
        if idx != 0
            && !direct_literal
            && (!info.declaration || self.closures.materialized.contains(&idx))
        {
            let wrapper = format!("{}.entry", info.symbol);
            let _ = writeln!(
                output,
                "func.func @{wrapper}(%self: !dyn.value, %receiver: !dyn.value, %args: !dyn.args, %argc: i64, %new_target: !dyn.value) -> !dyn.value attributes {{dyn.closed}} {{"
            );
            let mut args = Vec::new();
            if takes_self {
                args.push("%self".into());
            }
            if takes_receiver {
                args.push("%receiver".into());
            }
            if takes_new_target {
                args.push("%new_target".into());
            }
            if field_initializer {
                g.location()
                    .op(&mut output, "    %field_key = dyn.arg %args, %argc, 0");
                args.push("%field_key".into());
            }
            for i in 0..arg_count {
                g.location().op(
                    &mut output,
                    format_args!("    %a{i} = dyn.arg %args, %argc, {i}"),
                );
                args.push(format!("%a{i}"));
            }
            let mut types = vec!["!dyn.value"; args.len()];
            if info.takes_argument_vector(self.scoping) {
                args.extend(["%args".into(), "%argc".into()]);
                types.extend(["!dyn.args", "i64"]);
            }
            let types = types.join(", ");
            let _ = writeln!(
                output,
                "    %r = func.call @{}({}) : ({types}) -> !dyn.value",
                info.symbol,
                args.join(", ")
            );
            output.push_str("    return %r : !dyn.value\n");
            g.location().op(&mut output, "}");
        }
        if let Some(number_entry) = number_entry {
            output.push_str(&number_entry);
        }
        Ok(output)
    }
}

struct LoopTarget {
    labels: Vec<String>,
    brk: String,
    cont: Option<String>,
    unlabeled_break: bool,
    finally_depth: usize,
    close_on_break: bool,
}

struct FnGen<'m, 'a, 's> {
    m: &'m Module<'a, 's>,
    idx: usize,
    body_id: usize,
    body: String,
    span: Span,
    next_val: u32,
    next_blk: u32,
    terminated: bool,
    targets: Vec<LoopTarget>,
    pending_labels: Vec<String>,
    handlers: Vec<String>,
    finalizers: Vec<Finally>,
    disposal: Option<disposal::Scope>,
    exception_exit: Option<String>,
    flow: &'m mut ErrorFlow,
    observes_realm: bool,
    string_bounds: HashMap<String, u32>,
    constant_strings: HashMap<String, Vec<u8>>,
    locals: HashMap<SymbolId, String>,
    reaching_stores: HashMap<SymbolId, Flow>,
    strict_class: usize,
    arguments: Option<String>,
    eval_result: Option<String>,
}

impl<'m, 'a, 's> FnGen<'m, 'a, 's> {
    fn new(m: &'m Module<'a, 's>, idx: usize, flow: &'m mut ErrorFlow) -> Self {
        Self {
            m,
            idx,
            body_id: m.function_base + idx,
            body: String::new(),
            span: match m.fns[idx].node {
                FunctionNode::Script => m.program_span,
                node => node.span(),
            },
            next_val: 0,
            next_blk: 0,
            terminated: false,
            targets: Vec::new(),
            pending_labels: Vec::new(),
            handlers: Vec::new(),
            finalizers: Vec::new(),
            disposal: None,
            exception_exit: None,
            flow,
            observes_realm: false,
            string_bounds: HashMap::new(),
            constant_strings: HashMap::new(),
            locals: HashMap::new(),
            reaching_stores: HashMap::new(),
            strict_class: 0,
            arguments: None,
            eval_result: None,
        }
    }

    fn location(&self) -> Location<'_> {
        self.m.locations.at(self.span)
    }

    fn with_span<T>(&mut self, span: Span, emit: impl FnOnce(&mut Self) -> T) -> T {
        let previous = std::mem::replace(&mut self.span, span);
        let result = emit(self);
        self.span = previous;
        result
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
        self.m
            .locations
            .at(self.span)
            .op(&mut self.body, format_args!("    {s}"));
    }

    fn term(&mut self, s: String) {
        self.line(s);
        self.terminated = true;
        self.reaching_stores.clear();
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
            self.line(format!("cf.br {b}"));
        }
        let _ = writeln!(self.body, "  {b}:");
        self.terminated = false;
        self.reaching_stores.clear();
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

    /// Track bounds for ToString on known primitive SSA values. A bounded
    /// addition whose operands fit cannot produce the string-length error.
    fn bounded(&mut self, text: String, max_len: u32) -> String {
        let value = self.op(text);
        self.flow.seed(self.value_flow(&value), Fact::Primitive);
        self.string_bounds.insert(value.clone(), max_len);
        value
    }

    fn undefined(&mut self) -> String {
        self.bounded("dyn.undefined".into(), 9)
    }
    fn hole(&mut self) -> String {
        self.op("dyn.hole".into())
    }
    fn number(&mut self, d: f64) -> String {
        self.bounded(format!("dyn.number 0x{:016X}", d.to_bits()), 40)
    }
    fn string(&mut self, bytes: &[u8]) -> String {
        let value = self.bounded(
            format!("dyn.string {}", mlir_str(bytes)),
            bytes.len() as u32,
        );
        self.constant_strings.insert(value.clone(), bytes.to_vec());
        value
    }
    fn binary(&mut self, kind: &str, a: &str, b: &str) -> String {
        let op = format!("dyn.binary {kind} {a}, {b}");
        if kind != "add" {
            let can_coerce = !matches!(kind, "seq" | "sne")
                && !(self.string_bounds.contains_key(a) && self.string_bounds.contains_key(b));
            let numeric = matches!(
                kind,
                "sub"
                    | "mul"
                    | "div"
                    | "mod"
                    | "exp"
                    | "bitand"
                    | "bitor"
                    | "bitxor"
                    | "shl"
                    | "sar"
                    | "shr"
            );
            let result = if numeric && can_coerce {
                let result = self.op(op);
                self.flow.seed(self.value_flow(&result), Fact::Primitive);
                self.propagate_bigint(a, &result);
                self.propagate_bigint(b, &result);
                result
            } else {
                self.bounded(op, 40)
            };
            if can_coerce {
                self.check_coercion_exception(&result, &[a, b]);
            }
            return result;
        }
        const MAX_STRING_LENGTH: u32 = (1 << 29) - 24; // V8 on 64-bit targets
        if let Some(sum) = self
            .string_bounds
            .get(a)
            .zip(self.string_bounds.get(b))
            .and_then(|(&a, &b)| a.checked_add(b))
            && sum <= MAX_STRING_LENGTH
        {
            return self.bounded(op, sum.max(40));
        }
        let result = self.op(op);
        self.check_builtin_exception(&result);
        self.flow.seed(self.value_flow(&result), Fact::Primitive);
        self.propagate_bigint(a, &result);
        self.propagate_bigint(b, &result);
        result
    }
    fn unary(&mut self, kind: &str, a: &str) -> String {
        let op = format!("dyn.unary {kind} {a}");
        if kind == "tostring" {
            if let Some(&bound) = self.string_bounds.get(a) {
                return self.bounded(op, bound);
            }
            let result = self.op(op);
            self.flow.seed(self.value_flow(&result), Fact::Primitive);
            self.check_coercion_exception(&result, &[a]);
            return result;
        }
        let known_bounded = self.string_bounds.contains_key(a);
        let keeps_bigint = matches!(kind, "neg" | "tonumeric" | "bitnot" | "inc" | "dec");
        let result = if keeps_bigint && !known_bounded {
            let result = self.op(op);
            self.flow.seed(self.value_flow(&result), Fact::Primitive);
            self.propagate_bigint(a, &result);
            result
        } else {
            self.bounded(op, 40)
        };
        if !known_bounded && (keeps_bigint || kind == "plus") {
            self.check_coercion_exception(&result, &[a]);
        }
        result
    }
    fn truthy(&mut self, a: &str) -> String {
        self.op(format!("dyn.truthy {a}"))
    }
    // ---------------------------------------------------------------------
    // Bindings
    // ---------------------------------------------------------------------

    fn symbol(&self, id: &IdentifierReference<'_>) -> Option<SymbolId> {
        self.m.symbol(id)
    }

    fn slot(&mut self, sym: SymbolId) -> String {
        if self.m.host_lexical(sym) {
            let name = mlir_str(self.m.scoping.symbol_name(sym).as_bytes());
            return self.op(format!("dyn.test262.lexical_ref {name}"));
        }
        match &self.m.bindings[&sym] {
            Binding::Global { name, .. } => self.op(format!("dyn.global_ref @{name}")),
            _ => self.locals[&sym].clone(),
        }
    }

    fn open_cell(&mut self, sym: SymbolId, value: &str) {
        let cell = self.op(format!("dyn.cell {value}"));
        self.locals.insert(sym, cell);
        self.flow
            .connect(self.value_flow(value), self.binding_flow(sym));
    }

    fn load_binding(&mut self, sym: SymbolId) -> String {
        if self.m.host_lexical(sym) {
            return self.read_eval_global(self.m.scoping.symbol_name(sym), false);
        }
        if let Some(name) = self.eval_global_name(sym) {
            return self.read_eval_global(&name, false);
        }
        let slot = self.slot(sym);
        let value = if matches!(self.m.bindings[&sym], Binding::SelfName { .. }) {
            slot
        } else {
            self.op(format!("dyn.load {slot}"))
        };
        let source = self
            .reaching_stores
            .get(&sym)
            .cloned()
            .unwrap_or_else(|| self.binding_flow(sym));
        self.flow.connect(source, self.value_flow(&value));
        value
    }

    fn store_binding(&mut self, sym: SymbolId, value: &str) {
        if self.m.host_lexical(sym) {
            self.store_host_lexical(sym, value);
            return;
        }
        if let Some(name) = self.eval_global_name(sym) {
            self.assign_eval_global(&name, value);
            return;
        }
        let slot = self.slot(sym);
        self.line(format!("dyn.store {value}, {slot}"));
        let source = self.value_flow(value);
        self.flow.connect(source.clone(), self.binding_flow(sym));
        if self.tracks_reaching_store(sym) {
            self.reaching_stores.insert(sym, source);
        }
    }

    fn tracks_reaching_store(&self, sym: SymbolId) -> bool {
        !self.m.test262_host
            && !self.m.has_eval
            && self.m.eval_entry.is_none()
            && !self.m.closures.cells.contains(&sym)
            && match self.m.bindings[&sym] {
                Binding::Local { owner, .. } => owner == self.idx,
                Binding::Global { .. } => {
                    self.idx == 0
                        && !self.m.exposes_script_bindings()
                        && !self.m.globals_used_by_functions.contains(&sym)
                        && !self
                            .m
                            .linked
                            .is_some_and(|link| link.exports.contains(&sym))
                }
                _ => false,
            }
    }

    fn check_init(
        &mut self,
        value: &str,
        name: &str,
        may_throw: bool,
        message: Option<&str>,
    ) -> String {
        let diagnostic = message.map_or_else(String::new, |message| {
            format!(" {{message = {}}}", mlir_str(message.as_bytes()))
        });
        let result = self.op(format!(
            "dyn.check_init {value}, {}{diagnostic}",
            mlir_str(name.as_bytes())
        ));
        self.check_tdz_exception(&result, may_throw);
        self.flow
            .connect(self.value_flow(value), self.value_flow(&result));
        result
    }

    fn read_ident(&mut self, id: &IdentifierReference<'_>) -> Result<String> {
        let plan = self.prepare_eval_reference(id);
        self.read_ident_reference(id, &plan)
    }

    fn read_ident_reference(
        &mut self,
        id: &IdentifierReference<'_>,
        plan: &eval_variables::ReferencePlan,
    ) -> Result<String> {
        plan.dispatch(
            self,
            |_, _, value| Ok(value.into()),
            |g, fallback| match fallback {
                Fallback::Realm => Ok(g.read_eval_global(id.name.as_str(), false)),
                Fallback::Binding(symbol) => Ok(g.read_named_binding(symbol, id)),
                Fallback::Original => g.read_ident_base(id),
            },
        )
    }

    fn has_realm_binding(&self, name: &str) -> bool {
        intrinsics::realm_binding(name) || (self.m.test262_host && name == "$262")
    }

    fn read_ident_base(&mut self, id: &IdentifierReference<'_>) -> Result<String> {
        if self.symbol(id).is_none()
            && self.m.is_commonjs()
            && commonjs::PARAMS.contains(&id.name.as_str())
        {
            return Ok(self.wrapper_get(id.name.as_str()));
        }
        if let Some(global) = self.script_global(id).cloned() {
            return Ok(self.read_script_global(&global, id.name.as_str()));
        }
        if let Some(binding) = self.import_binding(id).cloned() {
            return self.read_module_binding(&binding, id.span);
        }
        let Some(sym) = self.symbol(id).filter(|s| self.m.bindings.contains_key(s)) else {
            return Ok(match id.name.as_str() {
                "arguments" if self.has_arguments_binding() => return self.read_arguments(id.span),
                name if self.m.host_script() => self.read_eval_global(name, false),
                "undefined" => self.undefined(),
                "NaN" => self.number(f64::NAN),
                "Infinity" => self.number(f64::INFINITY),
                "Array" if self.observes_realm => {
                    let ctor = self.realm_get("Array", false);
                    self.flow
                        .seed(self.value_flow(&ctor), Fact::ArrayConstructor);
                    ctor
                }
                "Array" => self.array_constructor(),
                name if self.has_realm_binding(name) => self.realm_get(name, false),
                name if is_host_global(name) => {
                    return unsupported(id.span, &format!("the global `{name}`"));
                }
                name if self.reads_realm_globals() => self.read_eval_global(name, false),
                name => {
                    self.throw_error("ReferenceError", &format!("{name} is not defined"));
                    self.undefined()
                }
            });
        };
        Ok(self.read_named_binding(sym, id))
    }

    fn read_named_binding(&mut self, sym: SymbolId, id: &IdentifierReference<'_>) -> String {
        let v = self.load_binding(sym);
        if self.binding_may_have_tdz(sym) {
            return self.check_init(
                &v,
                id.name.as_str(),
                self.tdz_exception_is_observable(sym, id.span.start),
                None,
            );
        }
        v
    }

    fn write_ident_base(&mut self, id: &IdentifierReference<'_>, value: &str) -> Result<()> {
        if self.symbol(id).is_none()
            && self.m.is_commonjs()
            && commonjs::PARAMS.contains(&id.name.as_str())
        {
            self.wrapper_set(id.name.as_str(), value);
            return Ok(());
        }
        if let Some(global) = self.script_global(id).cloned() {
            self.write_script_global(&global, id.name.as_str(), value);
            return Ok(());
        }
        if self.import_binding(id).is_some() {
            self.throw_error("TypeError", "Assignment to constant variable.");
            return Ok(());
        }
        let Some(sym) = self.symbol(id).filter(|s| self.m.bindings.contains_key(s)) else {
            if id.name == "arguments" && self.has_arguments_binding() {
                return self.write_arguments(id.span, value);
            }
            if self.m.host_script() {
                self.assign_eval_global(id.name.as_str(), value);
                return Ok(());
            }
            if self.has_realm_binding(id.name.as_str()) {
                let global = self.realm_global();
                let key = self.string(id.name.as_bytes());
                self.object_set(&global, &key, value);
                return Ok(());
            }
            let name = id.name.as_str();
            if self.m.dynamic_scope.is_some() && !matches!(name, "undefined" | "NaN" | "Infinity") {
                return unsupported(
                    id.span,
                    "assignment to a dynamically resolved global in compiled dynamic source",
                );
            }
            if is_host_global(name) {
                return unsupported(id.span, "assignment to an undeclared variable");
            }
            if self.reads_realm_globals() || !self.strict() {
                self.assign_eval_global(name, value);
                return Ok(());
            }
            if matches!(name, "undefined" | "NaN" | "Infinity") {
                self.throw_error(
                    "TypeError",
                    &format!("Cannot assign to read only property '{name}' of object '#<Object>'"),
                );
            } else {
                self.throw_error("ReferenceError", &format!("{name} is not defined"));
            }
            return Ok(());
        };
        self.write_named_binding(sym, id, value);
        Ok(())
    }

    fn write_named_binding(&mut self, sym: SymbolId, id: &IdentifierReference<'_>, value: &str) {
        if !self.strict() && self.borrowed_self_name(sym) {
            return;
        }
        if self.binding_may_have_tdz(sym) {
            let cur = self.load_binding(sym);
            self.check_init(
                &cur,
                id.name.as_str(),
                self.tdz_exception_is_observable(sym, id.span.start),
                None,
            );
        }
        match self.m.bindings[&sym] {
            Binding::ClassName { .. }
            | Binding::Local { konst: true, .. }
            | Binding::Global { konst: true, .. } => {
                let message = if self.m.closures.using_bindings.contains(&sym) {
                    "Assignment to using variable."
                } else {
                    "Assignment to constant variable."
                };
                self.throw_error("TypeError", message);
            }
            Binding::SelfName { .. } => {
                if self.strict() {
                    self.throw_error("TypeError", "Assignment to constant variable.");
                }
            }
            _ => self.store_binding(sym, value),
        }
    }

    fn strict(&self) -> bool {
        self.strict_class != 0 || self.m.is_strict(self.idx)
    }

    fn reset_lexical(&mut self, id: &BindingIdentifier<'_>) {
        self.reset_binding(id.symbol_id.get().expect("semantic ran"));
    }

    fn reset_binding(&mut self, sym: SymbolId) {
        if matches!(self.m.bindings[&sym], Binding::Global { .. }) {
            return;
        }
        let h = self.hole();
        if self.m.closures.cells.contains(&sym) {
            self.open_cell(sym, &h);
        } else {
            self.store_binding(sym, &h);
        }
    }

    fn function_body(&mut self, stmts: &[Statement<'_>]) -> Result<()> {
        self.enter_lexicals(stmts);
        self.hoist_functions(stmts);
        self.emit_resource_scoped_statements(stmts)
    }

    fn hoist_functions(&mut self, stmts: &[Statement<'_>]) {
        for s in stmts {
            let Some(function) = modules::hoistable(s) else {
                continue;
            };
            if let Some(sym) = self.m.closures.declaration_symbol(function)
                && let Some(&target) = self.m.closures.declarations.get(&sym)
                && self.m.closures.materialized.contains(&target)
                && self.m.fns[target].node.span() == function.span
            {
                let v = self.make_closure(target, "");
                let storage = self
                    .m
                    .eval_entry
                    .as_ref()
                    .and_then(|entry| entry.direct.as_ref())
                    .and_then(|direct| direct.hoist_targets.get(&sym))
                    .copied()
                    .unwrap_or(sym);
                if let Some(name) = self.eval_global_name(storage) {
                    self.define_eval_global(&name, Some(&v));
                } else {
                    self.store_binding(storage, &v);
                }
            }
        }
    }

    fn make_closure(&mut self, target: usize, inferred_name: &str) -> String {
        let f = &self.m.fns[target];
        let mut captures: Vec<_> = f
            .captures
            .iter()
            .map(|&sym| self.capture_operand(sym))
            .collect();
        let mut types: Vec<_> = f
            .captures
            .iter()
            .map(|&sym| self.m.capture_type(sym))
            .collect();
        if f.captures_this() {
            if self.m.receiver_is_cell(self.idx) {
                captures.push("%lexthis".into());
                types.push("!dyn.ref");
            } else {
                captures.push("%receiver".into());
                types.push("!dyn.value");
            }
        }
        if self.m.is_commonjs() {
            captures.push("%wrapper".into());
            types.push("!dyn.value");
        }
        if f.captures_arguments() {
            captures.push(self.arguments.clone().expect("parent arguments cell"));
            types.push("!dyn.ref");
        }
        if f.lexical_function() {
            for (used, value) in [
                (f.class.home, "%home"),
                (f.class.new_target, "%new_target"),
                (f.class.super_call, self.constructor_value()),
            ] {
                if used {
                    captures.push(value.into());
                    types.push("!dyn.value");
                }
            }
        }
        let name = if f.name.is_empty() {
            inferred_name
        } else {
            f.name
        };
        let span = f.method_source.unwrap_or_else(|| f.node.span());
        let source = &self.m.source.as_bytes()[span.start as usize..span.end as usize];
        let arity = f.length();
        let ordinary = matches!(f.node, FunctionNode::Ordinary(_))
            && !f.is_generator()
            && !f.is_async()
            && f.method_source.is_none();
        let spec = format!(
            "@{}.entry, {}, {}, {arity}, {ordinary} ({}) : ({}) -> !dyn.value",
            f.symbol,
            mlir_str(name.as_bytes()),
            mlir_str(source),
            captures.join(", "),
            types.join(", ")
        );
        self.emit_closure(f, self.function_id(target), &spec)
    }

    fn emit_closure(&mut self, f: &FnInfo<'_>, function_id: usize, spec: &str) -> String {
        let value = self.op(format!("dyn.closure {spec}"));
        let value = if f.is_generator() && f.is_async() {
            self.op(format!("dyn.async_generator.function {value}"))
        } else if f.is_generator() {
            self.op(format!("dyn.generator.function {value}"))
        } else if f.is_async() {
            self.op(format!("dyn.async.function {value}"))
        } else {
            value
        };
        self.flow
            .seed(self.value_flow(&value), Fact::Function(function_id));
        value
    }

    fn named_expr(&mut self, e: &Expression<'_>, name: &str) -> Result<String> {
        self.with_span(e.span(), |g| g.named_expr_at(e, name))
    }

    fn named_expr_at(&mut self, e: &Expression<'_>, name: &str) -> Result<String> {
        match unwrap(e) {
            e @ (Expression::ArrowFunctionExpression(_) | Expression::FunctionExpression(_)) => {
                Ok(self.make_closure(self.m.closures.expressions[&e.span().start], name))
            }
            Expression::ClassExpression(class) => self.class_value(class, name),
            _ => self.expr(e),
        }
    }

    // ---------------------------------------------------------------------
    // Statements
    // ---------------------------------------------------------------------

    fn stmts(&mut self, stmts: &[Statement<'_>]) -> Result<()> {
        self.function_body(stmts)
    }

    fn enter_lexicals(&mut self, stmts: &[Statement<'_>]) {
        for s in stmts {
            match s {
                Statement::ClassDeclaration(class) if let Some(id) = &class.id => {
                    self.reset_lexical(id);
                }
                Statement::VariableDeclaration(d) if d.kind.is_lexical() => {
                    for decl in &d.declarations {
                        self.reset_pattern(&decl.id);
                    }
                }
                Statement::FunctionDeclaration(f)
                    if let Some(sym) = self.m.closures.declaration_symbol(f)
                        && let Some(&target) = self.m.closures.declarations.get(&sym)
                        && self.m.fns[target].block_declaration =>
                {
                    self.reset_binding(sym);
                }
                _ => {}
            }
        }
    }

    fn emit_stmts(&mut self, stmts: &[Statement<'_>]) -> Result<()> {
        for s in stmts {
            if self.terminated {
                self.flow.discard_span(self.body_id, s.span());
            } else {
                self.stmt(s)?;
            }
        }
        Ok(())
    }

    fn stmt(&mut self, s: &Statement<'_>) -> Result<()> {
        self.with_span(s.span(), |g| g.stmt_at(s))
    }

    fn stmt_at(&mut self, s: &Statement<'_>) -> Result<()> {
        let labels = std::mem::take(&mut self.pending_labels);
        let is_loop = matches!(
            s,
            Statement::WhileStatement(_)
                | Statement::DoWhileStatement(_)
                | Statement::ForStatement(_)
                | Statement::ForInStatement(_)
                | Statement::ForOfStatement(_)
        );
        if !labels.is_empty()
            && !is_loop
            && !matches!(
                s,
                Statement::BlockStatement(_)
                    | Statement::LabeledStatement(_)
                    | Statement::SwitchStatement(_)
            )
        {
            // Any labeled statement is a `break` target (ECMA-262 14.13).
            let exit = self.block();
            self.targets.push(LoopTarget {
                labels,
                brk: exit.clone(),
                cont: None,
                unlabeled_break: false,
                finally_depth: self.finalizers.len(),
                close_on_break: false,
            });
            self.stmt(s)?;
            self.targets.pop();
            self.start(&exit);
            return Ok(());
        }
        match s {
            Statement::ClassDeclaration(class) => self.class_decl(class),
            Statement::EmptyStatement(_)
            | Statement::DebuggerStatement(_)
            | Statement::TSInterfaceDeclaration(_)
            | Statement::TSTypeAliasDeclaration(_) => Ok(()),
            Statement::TSEnumDeclaration(decl) if decl.declare => Ok(()),
            Statement::FunctionDeclaration(f) => {
                if let Some(&(lexical, Some(alias))) = self.m.closures.legacy.get(&f.span.start) {
                    let value = self.load_binding(lexical);
                    self.store_binding(alias, &value);
                }
                Ok(())
            }
            Statement::ImportDeclaration(_)
            | Statement::ExportDeclaration(_)
            | Statement::ExportNamedDeclaration(_)
            | Statement::ExportFromDeclaration(_)
            | Statement::ExportAllDeclaration(_)
            | Statement::ExportDefaultDeclaration(_) => self.module_statement(s),
            Statement::ExpressionStatement(e) => {
                if let Expression::CallExpression(call) = unwrap(&e.expression)
                    && self.require_call(call, false)?.is_some()
                {
                    return Ok(());
                }
                let value = self.expr(&e.expression)?;
                self.save_eval_result(&value);
                Ok(())
            }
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
                    unlabeled_break: false,
                    finally_depth: self.finalizers.len(),
                    close_on_break: false,
                });
                self.stmts(&b.body)?;
                self.targets.pop();
                self.start(&exit);
                Ok(())
            }
            Statement::IfStatement(i) => {
                if let Some(condition) = self.static_condition(&i.test) {
                    self.reset_eval_result();
                    let discarded = if condition {
                        i.alternate.as_ref()
                    } else {
                        Some(&i.consequent)
                    };
                    if let Some(discarded) = discarded {
                        self.flow.discard_span(self.body_id, discarded.span());
                    }
                    let branch = if condition {
                        Some(&i.consequent)
                    } else {
                        i.alternate.as_ref()
                    };
                    return branch.map_or(Ok(()), |stmt| self.stmt(stmt));
                }
                let t = self.expr(&i.test)?;
                self.reset_eval_result();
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
                self.reset_eval_result();
                if self.static_condition(&w.test) == Some(false) {
                    self.flow.discard_span(self.body_id, w.body.span());
                    return Ok(());
                }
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
                self.reset_eval_result();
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
                self.reset_eval_result();
                self.for_loop(f, labels)
            }
            Statement::ForInStatement(f) => {
                self.reset_eval_result();
                self.for_in(f, labels)
            }
            Statement::ForOfStatement(f) => {
                self.reset_eval_result();
                self.for_of(f, labels)
            }
            Statement::LabeledStatement(l) => {
                let mut labels = labels;
                labels.push(l.label.name.as_str().to_string());
                self.pending_labels = labels;
                self.stmt(&l.body)
            }
            Statement::BreakStatement(b) => {
                let target = match &b.label {
                    None => self.targets.iter().rev().find(|t| t.unlabeled_break),
                    Some(l) => self
                        .targets
                        .iter()
                        .rev()
                        .find(|t| t.labels.iter().any(|x| x == l.name.as_str())),
                };
                let Some(target) = target else {
                    return unsupported(b.span, "this break target");
                };
                self.complete(
                    Completion::Jump {
                        dest: target.brk.clone(),
                        depth: target.finally_depth,
                    },
                    None,
                );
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
                let Some((dest, depth)) = target.and_then(|t| {
                    Some((
                        t.cont.clone()?,
                        t.finally_depth + usize::from(t.close_on_break),
                    ))
                }) else {
                    return unsupported(c.span, "this continue target");
                };
                self.complete(Completion::Jump { dest, depth }, None);
                Ok(())
            }
            Statement::ReturnStatement(r) => {
                if self.idx == 0 && !self.m.is_commonjs() {
                    return unsupported(r.span, "top-level return");
                }
                let v = match &r.argument {
                    Some(e) => self.expr(e)?,
                    None => self.undefined(),
                };
                let function = &self.m.fns[self.idx];
                let v = if r.argument.is_some() && function.is_async() && function.is_generator() {
                    self.await_value(&v)
                } else {
                    v
                };
                self.complete(Completion::Return, Some(&v));
                Ok(())
            }
            Statement::ThrowStatement(t) => self.throw_statement(t),
            Statement::TryStatement(t) => self.try_stmt(t),
            Statement::SwitchStatement(s) => {
                self.reset_eval_result();
                self.switch_stmt(s, labels)
            }
            other => unsupported(other.span(), statement_name(other)),
        }
    }

    fn for_loop(&mut self, f: &ForStatement<'_>, labels: Vec<String>) -> Result<()> {
        if let Some(ForStatementInit::VariableDeclaration(d)) = &f.init
            && d.kind.is_using()
        {
            let asynchronous = d.kind.is_await_using().then_some(d.span);
            return self.with_disposal_scope(vec![d.span.start], asynchronous, |g| {
                g.emit_for_loop(f, labels)
            });
        }
        self.emit_for_loop(f, labels)
    }

    fn emit_for_loop(&mut self, f: &ForStatement<'_>, labels: Vec<String>) -> Result<()> {
        let binary_join = self.binary_loop_guard(f)?;
        let mut iteration_cells = Vec::new();
        match &f.init {
            None => {}
            Some(ForStatementInit::VariableDeclaration(d)) => {
                if d.kind.is_lexical() {
                    for decl in &d.declarations {
                        self.reset_pattern(&decl.id);
                        for id in decl.id.get_binding_identifiers() {
                            let sym = id.symbol_id.get().expect("semantic ran");
                            if d.kind == VariableDeclarationKind::Let
                                && self.m.closures.cells.contains(&sym)
                            {
                                iteration_cells.push(sym);
                            }
                        }
                    }
                }
                self.var_decl(d)?;
            }
            Some(init) => {
                self.expr(init.to_expression())?;
            }
        }
        if f.test
            .as_ref()
            .is_some_and(|test| self.static_condition(test) == Some(false))
        {
            self.flow.discard_span(self.body_id, f.body.span());
            if let Some(update) = &f.update {
                self.flow.discard_span(self.body_id, update.span());
            }
            return Ok(());
        }
        let cond = self.block();
        let body = self.block();
        let update = self.block();
        let exit = self.block();
        // The initializers have their own bindings. Copy those before the
        // first test, then copy the current bindings before each update.
        self.copy_iteration_cells(&iteration_cells);
        self.branch_to_iteration(&cond, &iteration_cells);
        let mut args = Vec::new();
        for &sym in &iteration_cells {
            let arg = self.val();
            args.push(format!("{arg}: !dyn.ref"));
            self.locals.insert(sym, arg);
        }
        let args = if args.is_empty() {
            String::new()
        } else {
            format!("({})", args.join(", "))
        };
        let _ = writeln!(self.body, "  {cond}{args}:");
        self.terminated = false;
        if let Some(test) = &f.test {
            let t = self.expr(test)?;
            let c = self.truthy(&t);
            self.term(format!("cf.cond_br {c}, {body}, {exit}"));
        }
        self.start(&body);
        self.loop_body(labels, &exit, &update, &f.body)?;
        self.start(&update);
        self.copy_iteration_cells(&iteration_cells);
        if let Some(u) = &f.update {
            self.expr(u)?;
        }
        self.branch_to_iteration(&cond, &iteration_cells);
        self.start(&exit);
        if let Some(join) = binary_join {
            self.jump(&join);
            self.start(&join);
        }
        Ok(())
    }

    fn copy_iteration_cells(&mut self, cells: &[SymbolId]) {
        for &sym in cells {
            let v = self.load_binding(sym);
            self.open_cell(sym, &v);
        }
    }

    fn branch_to_iteration(&mut self, dest: &str, cells: &[SymbolId]) {
        let mut args = String::new();
        if !cells.is_empty() {
            let values: Vec<_> = cells.iter().map(|sym| self.locals[sym].as_str()).collect();
            let types = vec!["!dyn.ref"; cells.len()].join(", ");
            args = format!("({} : {types})", values.join(", "));
        }
        self.term(format!("cf.br {dest}{args}"));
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
            unlabeled_break: true,
            finally_depth: self.finalizers.len(),
            close_on_break: false,
        });
        self.stmt(body)?;
        self.targets.pop();
        Ok(())
    }

    fn var_decl(&mut self, d: &VariableDeclaration<'_>) -> Result<()> {
        let disposal = self.uses_disposal(d)?;
        for decl in &d.declarations {
            match &decl.init {
                Some(init) => {
                    let v = if let BindingPattern::BindingIdentifier(id) = &decl.id {
                        self.named_expr(init, id.name.as_str())?
                    } else {
                        self.expr(init)?
                    };
                    if disposal {
                        self.register_disposable(&v, d.kind == VariableDeclarationKind::AwaitUsing);
                    }
                    self.bind_pattern(&decl.id, &v, PatternOrigin::Expression(init))?;
                }
                None if d.kind == VariableDeclarationKind::Let => {
                    let u = self.undefined();
                    self.bind_pattern(&decl.id, &u, PatternOrigin::Nested)?;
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
        self.with_span(e.span(), |g| g.expr_at(e))
    }

    fn expr_at(&mut self, e: &Expression<'_>) -> Result<String> {
        match e {
            Expression::RegExpLiteral(literal) => self.regexp_literal(literal),
            Expression::NumericLiteral(n) => Ok(self.number(n.value)),
            Expression::BigIntLiteral(n) => Ok(self.bigint_literal(n)),
            Expression::StringLiteral(s) => Ok(self.string(s.value.as_bytes())),
            Expression::BooleanLiteral(b) => Ok(self.bounded(format!("dyn.bool {}", b.value), 5)),
            Expression::NullLiteral(_) => Ok(self.bounded("dyn.null".into(), 4)),
            Expression::Identifier(id) => {
                let value = self.read_ident(id)?;
                Ok(self.hint_value(value, id.span))
            }
            Expression::ThisExpression(t) => self.this_value(t.span),
            Expression::NewTarget(_) => Ok("%new_target".into()),
            Expression::ClassExpression(class) => self.class_value(class, ""),
            Expression::PrivateInExpression(expr) => self.private_in(expr),
            Expression::ArrayExpression(a) => self.array_literal(a),
            Expression::ObjectExpression(o) => self.object_literal(o),
            Expression::StaticMemberExpression(_)
            | Expression::ComputedMemberExpression(_)
            | Expression::PrivateFieldExpression(_) => {
                let member = e.as_member_expression().unwrap();
                if let Some(value) = self.fold_json_member(member) {
                    return Ok(value);
                }
                if let Some(value) = self.linked_member(member)? {
                    return Ok(value);
                }
                if let Some(value) = self.intl_function_value(member)? {
                    return Ok(value);
                }
                let reference = self.member_reference(member)?;
                Ok(self.get_reference(&reference, member.span()))
            }
            Expression::NewExpression(n) => self.construct(n),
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
            Expression::TaggedTemplateExpression(t) => self.tagged_template(t),
            Expression::ChainExpression(chain) => self.chain_value(chain),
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
                    BinaryOperator::In => "object.has",
                    BinaryOperator::Instanceof => "instanceof",
                };
                let l = self.expr(&b.left)?;
                let r = self.expr(&b.right)?;
                if matches!(b.operator, BinaryOperator::In | BinaryOperator::Instanceof) {
                    return Ok(self.checked_object_op(format!("dyn.{kind} {l}, {r}")));
                }
                if self.should_specialize_sub(kind, &b.left, &b.right) {
                    self.hinted_sub(&l, &r)
                } else {
                    Ok(self.binary(kind, &l, &r))
                }
            }
            Expression::LogicalExpression(l) => {
                if let Some(selected) = static_conditions::literal_short_circuit(l) {
                    if std::ptr::eq(selected, &l.left) {
                        self.flow.discard_span(self.body_id, l.right.span());
                    }
                    return self.expr(selected);
                }
                let lhs = self.expr(&l.left)?;
                self.short_circuit(l.operator, &lhs, |g| g.expr(&l.right))
            }
            Expression::ConditionalExpression(c) => {
                if let Some(condition) = self.static_condition(&c.test) {
                    let (selected, discarded) = if condition {
                        (&c.consequent, &c.alternate)
                    } else {
                        (&c.alternate, &c.consequent)
                    };
                    self.flow.discard_span(self.body_id, discarded.span());
                    return self.expr(selected);
                }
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
                let result = self.start_with_arg(&join);
                self.flow
                    .connect(self.value_flow(&a), self.value_flow(&result));
                self.flow
                    .connect(self.value_flow(&b), self.value_flow(&result));
                Ok(result)
            }
            Expression::UnaryExpression(u) => self.unary_expr(u),
            Expression::UpdateExpression(u) => {
                if let Some(member) = u.argument.as_member_expression() {
                    return self.update_property(member, u.operator, u.prefix);
                }
                let SimpleAssignmentTarget::AssignmentTargetIdentifier(id) = &u.argument else {
                    return unsupported(u.span, "updating a property");
                };
                let old = self.read_ident(id)?;
                let old = self.unary("tonumeric", &old);
                let new = self.numeric_update(u.operator, &old);
                self.write_ident(id, &new)?;
                Ok(if u.prefix { new } else { old })
            }
            Expression::AssignmentExpression(a) => self.assign(a),
            Expression::AwaitExpression(node) => self.await_expression(node),
            Expression::YieldExpression(node) => self.yield_expression(node),
            Expression::CallExpression(c) => {
                let value = self.call(c)?;
                Ok(self.hint_value(value, c.span))
            }
            Expression::ImportMeta(_) => unsupported(e.span(), "import.meta escaping as a value"),
            Expression::ImportExpression(import) => self.dynamic_import(import),
            Expression::FunctionExpression(_) | Expression::ArrowFunctionExpression(_) => {
                self.named_expr(e, "")
            }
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
                let c = self.op(format!("dyn.is_nullish {lhs}"));
                self.term(format!(
                    "cf.cond_br {c}, {rhs_b}, {join}({lhs} : !dyn.value)"
                ));
            }
        }
        self.start(&rhs_b);
        let r = rhs(self)?;
        self.term(format!("cf.br {join}({r} : !dyn.value)"));
        let result = self.start_with_arg(&join);
        self.flow
            .connect(self.value_flow(lhs), self.value_flow(&result));
        self.flow
            .connect(self.value_flow(&r), self.value_flow(&result));
        Ok(result)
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
        if u.operator == UnaryOperator::Delete {
            return self.delete(&u.argument);
        }
        if u.operator == UnaryOperator::Typeof
            && let Expression::Identifier(id) = unwrap(&u.argument)
        {
            let plan = self.prepare_eval_reference(id);
            return plan.dispatch(
                self,
                |g, _, value| Ok(g.unary("typeof", value)),
                |g, fallback| {
                    let value = match fallback {
                        Fallback::Realm => g.read_eval_global(id.name.as_str(), true),
                        Fallback::Binding(symbol) => g.read_named_binding(symbol, id),
                        Fallback::Original => return g.typeof_ident(id),
                    };
                    Ok(g.unary("typeof", &value))
                },
            );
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

    fn typeof_ident(&mut self, id: &IdentifierReference<'_>) -> Result<String> {
        if let Some(value) = self.intl_namespace_typeof(id)? {
            return Ok(value);
        }
        if self.symbol(id).is_none()
            && self.m.is_commonjs()
            && commonjs::PARAMS.contains(&id.name.as_str())
        {
            let value = self.wrapper_get(id.name.as_str());
            return Ok(self.unary("typeof", &value));
        }
        if let Some(global) = self.script_global(id).cloned() {
            let value = self.read_script_global(&global, id.name.as_str());
            return Ok(self.unary("typeof", &value));
        }
        match self.symbol(id) {
            Some(sym) if self.direct_declaration(sym).is_some() => {
                return Ok(self.string(b"function"));
            }
            Some(sym) if let Some(name) = self.eval_global_name(sym) => {
                let value = self.read_eval_global(&name, true);
                return Ok(self.unary("typeof", &value));
            }
            None if id.name == "arguments" && self.has_arguments_binding() => {}
            None if self.m.host_script() => {
                let value = self.read_eval_global(id.name.as_str(), true);
                return Ok(self.unary("typeof", &value));
            }
            None if id.name.as_str() == "Array" && !self.observes_realm => {
                return Ok(self.string(b"function"));
            }
            None if self.has_realm_binding(id.name.as_str()) => {
                let value = self.realm_get(id.name.as_str(), true);
                return Ok(self.unary("typeof", &value));
            }
            None if is_host_global(id.name.as_str()) => {
                if let Some(kind) = self.static_node_global_type(id.name.as_str()) {
                    return Ok(self.string(kind));
                }
                return unsupported(id.span, &format!("the global `{}`", id.name.as_str()));
            }
            None if self.reads_realm_globals() => {
                let value = self.read_eval_global(id.name.as_str(), true);
                return Ok(self.unary("typeof", &value));
            }
            None if !matches!(id.name.as_str(), "undefined" | "NaN" | "Infinity") => {
                return Ok(self.string(b"undefined"));
            }
            _ => {}
        }
        let value = self.read_ident_base(id)?;
        let value = self.hint_value(value, id.span);
        Ok(self.unary("typeof", &value))
    }

    fn assign(&mut self, a: &AssignmentExpression<'_>) -> Result<String> {
        if let Some(member) = a.left.as_member_expression() {
            return self.assign_property(member, a.operator, &a.right);
        }
        let AssignmentTarget::AssignmentTargetIdentifier(id) = &a.left else {
            let value = self.expr(&a.right)?;
            self.assign_target(&a.left, &value, PatternOrigin::Expression(&a.right))?;
            return Ok(value);
        };
        let kind = match a.operator {
            AssignmentOperator::Assign => {
                return self.write_ident_with(id, |g| g.named_expr(&a.right, id.name.as_str()));
            }
            AssignmentOperator::LogicalAnd => Some(LogicalOperator::And),
            AssignmentOperator::LogicalOr => Some(LogicalOperator::Or),
            AssignmentOperator::LogicalNullish => Some(LogicalOperator::Coalesce),
            _ => None,
        };
        if let Some(op) = kind {
            let cur = self.read_ident(id)?;
            return self.short_circuit(op, &cur, |g| {
                let v = g.named_expr(&a.right, id.name.as_str())?;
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
        self.with_span(c.span(), |g| g.call_at(c))
    }

    fn call_at(&mut self, c: &CallExpression<'_>) -> Result<String> {
        if let Some(value) = self.require_call(c, true)? {
            return Ok(value);
        }
        if c.optional {
            return unsupported(c.span, "optional calls");
        }
        let callee = unwrap(&c.callee);
        if matches!(callee, Expression::Super(_)) {
            return self.super_call(c);
        }
        self.register_test262_script(c)?;
        if let Some(result) = self.call_ffi(c)? {
            return Ok(result);
        }
        if let Some(result) = self.intl_call(c)? {
            return Ok(result);
        }
        if iterators::has_spread(&c.arguments) {
            let (value, receiver, _) =
                self.evaluate_call_target(callee, calls::CallTargetUse::Property(callee.span()))?;
            return self.call_spread_target(c, callee, &value, &receiver);
        }
        if let Some(result) = self.call_registered(c)? {
            return Ok(result);
        }

        if let Some(result) = self.direct_call(c, callee)? {
            return Ok(result);
        }

        let (value, receiver, intrinsic) =
            self.evaluate_call_target(callee, calls::CallTargetUse::Call)?;
        self.call_evaluated(c, callee, &value, &receiver, intrinsic)
    }

    fn call_evaluated(
        &mut self,
        c: &CallExpression<'_>,
        callee: &Expression<'_>,
        value: &str,
        receiver: &str,
        intrinsic: Option<usize>,
    ) -> Result<String> {
        let args = self.call_arguments(&c.arguments)?;
        if let Some(result) = self.call_dynamic_forwarder(c, value, receiver, &args)? {
            return Ok(result);
        }
        if let Some(result) = self.call_eval(c, value, receiver, &args)? {
            return Ok(result);
        }
        if let Some(result) =
            self.call_dynamic_alias(callee, value, Some(receiver), &c.arguments, &args, c.span)?
        {
            return Ok(result);
        }
        let Some(id) = intrinsic else {
            return Ok(self.checked_value_call(callee, value, Some(receiver), &args, c.span));
        };
        let label = self.callee_label(callee);
        let args_text = args.join(", ");
        let result = self.op(format!(
            "dyn.array.invoke {value}, {receiver}({args_text}) {label}, {id}"
        ));
        self.check_call(&result, None, value, Some(&args), c.span);
        Ok(result)
    }
}

fn statement_name(s: &Statement<'_>) -> &'static str {
    match s {
        Statement::ForInStatement(_) => "for-in loops",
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
    static_conditions::node_global_type(name).is_some()
        || matches!(
            name,
            // ECMA-262 global object properties and intrinsics
            "globalThis" | "Object" | "Function" | "Array" | "Number" | "parseFloat" | "parseInt"
            | "Boolean" | "String" | "Symbol" | "Date" | "Promise" | "RegExp" | "Error"
            | "AggregateError" | "EvalError" | "RangeError" | "ReferenceError" | "SyntaxError"
            | "TypeError" | "URIError" | "JSON" | "Intl" | "ArrayBuffer" | "Atomics"
            | "Uint8Array" | "Int8Array" | "Uint16Array" | "Int16Array" | "Uint32Array"
            | "Int32Array" | "Float16Array" | "Float32Array" | "Float64Array"
            | "Uint8ClampedArray" | "BigUint64Array" | "BigInt64Array" | "DataView" | "Map"
            | "BigInt" | "Set" | "WeakMap" | "WeakSet" | "Proxy" | "Reflect"
            | "FinalizationRegistry" | "WeakRef" | "decodeURI" | "decodeURIComponent"
            | "encodeURI" | "encodeURIComponent" | "escape" | "unescape" | "eval"
            | "Iterator" | "SharedArrayBuffer" | "DisposableStack"
            | "AsyncDisposableStack" | "SuppressedError"
            // Node.js and web-platform globals
            | "console" | "process" | "Buffer" | "global" | "require" | "module" | "exports"
            | "__filename" | "__dirname" | "setTimeout" | "clearTimeout" | "setInterval"
            | "clearInterval" | "setImmediate" | "clearImmediate" | "queueMicrotask"
            | "URLSearchParams"
        )
}
