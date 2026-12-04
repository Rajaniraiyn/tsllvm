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
mod arguments;
mod arrays;
mod async_functions;
mod bigint;
mod binary_loops;
mod bindings;
mod calls;
mod classes;
mod closures;
mod console_format;
mod direct_calls;
mod disposal;
mod dynamic_function;
use classes::{ClassContext, Classes, PropertyReference};
mod eval;
mod exceptions;
mod expressions;
mod ffi;
mod functions;
mod generator_fusion;
mod generators;
mod graph;
mod guards;
mod hinted_entries;
mod intl;
mod intrinsics;
mod iterators;
mod json;
mod locations;
mod mlir_text;
mod objects;
mod operators;
mod optional_chain;
mod pattern_diagnostics;
mod patterns;
mod private_async;
mod private_properties;
mod process;
mod regexp;
mod stack_sites;
mod statements;
mod static_conditions;
mod switch;
mod tagged_templates;
mod test262;
mod text;
mod throw_sites;
mod type_hints;

use crate::analysis::{
    constructor_callee, has_spread, intl_literal_member, intl_realm_owner, is_formatter,
    is_host_global, is_intl_function, literal_short_circuit, member_path, node_global_type,
    observes_intl_global, observes_primitive_prototypes, observes_realm, property_name,
    realm_binding, references_eval, unwrap,
};
use crate::diagnostics::CompileError;
use crate::hints::Hints;
use crate::modules::Linked;
use closures::{Closures, FnInfo, FunctionNode};
use eval::variables::Fallback;
use exceptions::{Completion, ErrorFlow, Fact, Finally, Flow};
use graph::symbols::{commonjs_named, default_name, global_name};
pub(crate) use graph::{emit_graph, emit_library};
use locations::{Location, Locations};
use mlir_text::{FunctionBuilder, mlir_str, sanitize};
use operators::{BinOp, UnOp};
use pattern_diagnostics::PatternOrigin;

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

/// How to lower one standalone program (no linked module graph).
pub(crate) struct EmitOptions<'s> {
    pub hints: Hints,
    pub path: &'s Path,
    pub test262_host: bool,
    pub commonjs_path: Option<&'s Path>,
    pub entry_path: Option<&'s Path>,
}

pub(crate) fn emit_module<'a, 's>(
    program: &'a Program<'a>,
    scoping: &'s Scoping,
    options: EmitOptions<'s>,
) -> Result<String> {
    let legacy = annex_b::prepare(program, scoping);
    let observes_stack = stack_sites::may_observe(program);
    let mut hints = options.hints;
    // A program that may print a built-in Error is emitted again with stack
    // sites, so programs that never print one keep the cheaper lowering.
    for tracks_stack_sites in [observes_stack, true] {
        let locations = Locations::new(options.path, program.source_text);
        let mut module = closures::analyze(
            program,
            scoping,
            None,
            legacy.as_ref(),
            locations,
            tracks_stack_sites,
        )?;
        module.hints = hints;
        module.entry_path = options.entry_path;
        module.test262_host = options.test262_host;
        module.test262_script_globals = options.test262_host && module.uses_test262_eval(program);
        module.throw_display_path = options.commonjs_path.map(|path| path.display().to_string());
        if let Some(out) = module.emit(program)? {
            return Ok(out);
        }
        hints = std::mem::take(&mut module.hints);
    }
    unreachable!("a program emitted with stack sites needs no second emission")
}

struct Module<'a, 's> {
    scoping: &'s Scoping,
    source: &'a str,
    tracks_stack_sites: bool,
    throw_display_path: Option<String>,
    program_span: Span,
    locations: Locations,
    entry_path: Option<&'s Path>,
    initializers: HashMap<SymbolId, dynamic_function::calls::Initializer<'a>>,
    // The dynamic call guard checks the actual value of each borrowed candidate.
    dynamic_sources: HashMap<SymbolId, dynamic_function::calls::Candidate>,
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
    private_number_formatters: intl::private::PrivateFormatters,
    private_properties: private_properties::PrivateProperties,
    globals_used_by_functions: std::collections::HashSet<SymbolId>,
    direct_eval_sites: HashMap<u32, eval::direct::DirectSite>,
    eval_variables: eval::variables::EvalVariables,
    eval_entry: Option<eval::script::EvalEntry>,
    dynamic_scope: Option<dynamic_function::DynamicScope>,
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
    takes_self: bool,
    tail_calls: Vec<Span>,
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
            takes_self: false,
            tail_calls: Vec::new(),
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
}
