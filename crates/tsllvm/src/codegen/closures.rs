use std::collections::{HashMap, HashSet};

use oxc_ast_visit::{Visit, walk};
use oxc_syntax::scope::{ScopeFlags, ScopeId};

use super::*;

#[path = "classes/collect.rs"]
mod class_collect;
use class_collect::ClassScope;

#[derive(Clone, Copy)]
pub(super) enum FunctionNode<'a> {
    Script,
    Field(&'a PropertyDefinition<'a>),
    StaticBlock(&'a StaticBlock<'a>),
    Ordinary(&'a Function<'a>),
    Arrow(&'a ArrowFunctionExpression<'a>),
}

impl<'a> FunctionNode<'a> {
    pub(super) fn params(self) -> Option<&'a FormalParameters<'a>> {
        match self {
            Self::Script | Self::Field(_) | Self::StaticBlock(_) => None,
            Self::Ordinary(f) => Some(&f.params),
            Self::Arrow(f) => Some(&f.params),
        }
    }

    pub(super) fn span(self) -> Span {
        match self {
            Self::Script => unreachable!(),
            Self::Field(f) => f.span,
            Self::StaticBlock(b) => b.span,
            Self::Ordinary(f) => f.span,
            Self::Arrow(f) => f.span,
        }
    }
}

pub(super) struct FnInfo<'a> {
    pub(super) node: FunctionNode<'a>,
    pub(super) scope: ScopeId,
    pub(super) symbol: String,
    pub(super) name: &'a str,
    pub(super) parent: usize,
    pub(super) declaration: bool,
    pub(super) block_declaration: bool,
    pub(super) self_name: Option<SymbolId>,
    pub(super) captures: Vec<SymbolId>,
    pub(super) uses_this: bool,
    pub(super) uses_arguments: bool,
    pub(super) arguments_var: Option<SymbolId>,
    pub(super) separate_parameters: Vec<SymbolId>,
    pub(super) method_source: Option<Span>,
    pub(super) class: ClassContext,
}

#[derive(Default)]
pub(super) struct Closures {
    pub(super) declarations: HashMap<SymbolId, usize>,
    pub(super) legacy: HashMap<u32, (SymbolId, Option<SymbolId>)>,
    pub(super) expressions: HashMap<u32, usize>,
    pub(super) immediate: HashSet<u32>,
    pub(super) materialized: HashSet<usize>,
    pub(super) cells: HashSet<SymbolId>,
    pub(super) control_flow_tdz: HashSet<SymbolId>,
    pub(super) capture_tdz_diagnostics: HashSet<SymbolId>,
    parameter_tdz: HashSet<SymbolId>,
    pub(super) var_initializers: HashSet<SymbolId>,
    pub(super) using_bindings: HashSet<SymbolId>,
    pub(super) decl_ends: HashMap<SymbolId, u32>,
    pub(super) self_names: HashMap<SymbolId, usize>,
    pub(super) classes: Classes,
}

impl Closures {
    pub(super) fn declaration_symbol(&self, f: &Function<'_>) -> Option<SymbolId> {
        self.legacy
            .get(&f.span.start)
            .map(|&(sym, _)| sym)
            .or_else(|| f.id.as_ref()?.symbol_id.get())
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn capture_operand(&mut self, symbol: SymbolId) -> String {
        if self.m.closures.cells.contains(&symbol) {
            self.slot(symbol)
        } else {
            self.load_binding(symbol)
        }
    }

    pub(super) fn capture_op(&self, index: usize, ty: &str) -> String {
        let entry = &self.m.fns[self.idx].symbol;
        format!("dyn.capture %self, {index} {{environment = @{entry}.entry}} : {ty}")
    }
}

#[derive(Clone, Copy)]
pub(super) enum Use {
    Value,
    Call,
    Typeof,
}

pub(super) struct Collector<'a, 's> {
    program: &'a Program<'a>,
    scoping: &'s Scoping,
    fns: Vec<FnInfo<'a>>,
    closures: Closures,
    owner: usize,
    uses: Vec<(usize, SymbolId, Use)>,
    direct_decls: HashSet<u32>,
    var_inits: HashSet<SymbolId>,
    initializers: HashMap<SymbolId, dynamic_calls::Initializer<'a>>,
    erased_scopes: HashSet<ScopeId>,
    error: Result<()>,
    method_sources: HashMap<u32, Span>,
    class_stack: Vec<ClassScope<'a>>,
    class_methods: HashMap<u32, ClassContext>,
    class_expression_names: HashSet<SymbolId>,
    scopes: Vec<ScopeId>,
    direct_eval_sites: HashMap<u32, direct_eval::DirectSite>,
    commonjs_goal: bool,
    external_privates: HashMap<String, SymbolId>,
    eval_context: Option<&'s direct_eval::DirectEntry>,
    eval_calls: Vec<&'a CallExpression<'a>>,
    local_calls: Vec<&'a CallExpression<'a>>,
    eval_references: Vec<eval_variables::Reference<'a>>,
    may_have_eval: bool,
    simple_catches: HashSet<SymbolId>,
}

pub(super) fn analyze<'a, 's>(
    program: &'a Program<'a>,
    scoping: &'s Scoping,
    linked: Option<&'s Linked<'s>>,
    legacy: Option<&'s annex_b::AnnexB>,
    locations: Locations,
) -> Result<Module<'a, 's>> {
    analyze_program(program, scoping, linked, legacy, locations, None)
}

pub(super) fn analyze_program<'a, 's>(
    program: &'a Program<'a>,
    scoping: &'s Scoping,
    linked: Option<&'s Linked<'s>>,
    legacy: Option<&'s annex_b::AnnexB>,
    locations: Locations,
    eval: Option<&eval_script::EvalEntry>,
) -> Result<Module<'a, 's>> {
    let scoping = legacy.map_or(scoping, |legacy| &legacy.scoping);
    let root = program.scope_id.get().expect("semantic ran");
    let mut c = Collector {
        program,
        scoping,
        fns: vec![FnInfo {
            node: FunctionNode::Script,
            scope: root,
            symbol: linked.map_or_else(|| "tsjs_main".into(), |m| format!("mod{}.eval", m.id)),
            name: "",
            parent: 0,
            declaration: false,
            block_declaration: false,
            self_name: None,
            captures: vec![],
            uses_this: false,
            uses_arguments: false,
            arguments_var: None,
            separate_parameters: Vec::new(),
            method_source: None,
            class: ClassContext::default(),
        }],
        closures: Closures {
            legacy: legacy.map_or_else(HashMap::new, |legacy| legacy.declarations.clone()),
            ..Closures::default()
        },
        owner: 0,
        uses: vec![],
        direct_decls: HashSet::new(),
        var_inits: HashSet::new(),
        initializers: HashMap::new(),
        erased_scopes: HashSet::new(),
        error: Ok(()),
        method_sources: HashMap::new(),
        class_stack: vec![],
        class_methods: HashMap::new(),
        class_expression_names: HashSet::new(),
        scopes: vec![],
        direct_eval_sites: HashMap::new(),
        commonjs_goal: program.source_type.is_commonjs(),
        external_privates: eval
            .and_then(|entry| entry.direct.as_ref())
            .map_or_else(HashMap::new, |direct| direct.private_brands.clone()),
        eval_context: eval.and_then(|entry| entry.direct.as_ref()),
        eval_calls: Vec::new(),
        local_calls: Vec::new(),
        eval_references: Vec::new(),
        may_have_eval: scoping.root_unresolved_references().contains_key("eval")
            || scoping
                .symbol_ids()
                .any(|symbol| scoping.symbol_name(symbol) == "eval"),
        simple_catches: HashSet::new(),
    };
    c.mark_direct(&program.body);
    c.visit_program(program);
    c.error?;
    let legacy_var_aliases: HashSet<_> = c
        .closures
        .legacy
        .values()
        .filter_map(|&(_, alias)| alias)
        .collect();
    c.var_inits.extend(legacy_var_aliases.iter().copied());
    let owners: HashMap<_, _> = c
        .fns
        .iter()
        .enumerate()
        .filter(|(_, f)| !matches!(f.node, FunctionNode::Field(_)))
        .map(|(i, f)| (f.scope, i))
        .collect();
    let mut m = Module {
        scoping,
        source: program.source_text,
        throw_display_path: None,
        program_span: program.span,
        locations,
        initializers: c.initializers,
        dynamic_sources: eval
            .and_then(|entry| entry.direct.as_ref())
            .map_or_else(HashMap::new, |entry| entry.source_candidates.clone()),
        commonjs_goal: program.source_type.is_commonjs(),
        fns: c.fns,
        bindings: HashMap::new(),
        closures: c.closures,
        hints: Default::default(),
        linked,
        function_base: 0,
        test262_host: false,
        test262_script_globals: false,
        script_goal: program.source_type.is_script(),
        dynamic_scope: None,
        has_dynamic_constructor: false,
        has_eval: scoping.root_unresolved_references().contains_key("eval"),
        observes_primitive_prototypes: linked.is_none()
            && intl_prototypes::observes_primitive_prototypes(program, scoping),
        observes_intl_global: linked.is_none()
            && intl_prototypes::observes_intl_global(program, scoping),
        private_number_formatters: intl_private::collect(program, scoping),
        eval_entry: None,
        entry_path: None,
        direct_eval_sites: c.direct_eval_sites,
        eval_variables: Default::default(),
    };

    let used_class_bindings: HashSet<_> = m
        .closures
        .classes
        .names
        .values()
        .chain(m.closures.classes.private.values())
        .copied()
        .chain(
            m.direct_eval_sites
                .values()
                .flat_map(|site| site.symbols(scoping)),
        )
        .collect();
    for &(sym, owner) in &m.closures.classes.bindings {
        if used_class_bindings.contains(&sym) {
            m.bindings.insert(sym, Binding::ClassName { owner });
            m.closures.cells.insert(sym);
        }
    }
    for sym in scoping.symbol_ids() {
        let flags = scoping.symbol_flags(sym);
        let declaration = m.closures.declarations.get(&sym).copied();
        if let Some(&owner) = m.closures.self_names.get(&sym) {
            m.bindings.insert(sym, Binding::SelfName { owner });
            continue;
        }
        if declaration.is_none()
            // Oxc can retain the Function flag on a reused var binding.
            && !legacy_var_aliases.contains(&sym)
            && (flags.is_function() || (!flags.is_variable() && !flags.is_class()))
        {
            continue;
        }
        if flags.is_class() && c.class_expression_names.contains(&sym) {
            continue;
        }
        let owner_scope = scoping
            .scope_ancestors(scoping.symbol_scope_id(sym))
            .find(|&s| {
                let flags = scoping.scope_flags(s);
                owners.contains_key(&s) || flags.is_function() || flags.is_top()
            })
            .expect("script or function");
        if c.erased_scopes.contains(&owner_scope) {
            continue;
        }
        let Some(&owner) = owners.get(&owner_scope) else {
            return unsupported(scoping.symbol_span(sym), "bindings in unsupported syntax");
        };
        let lexical = declaration.is_some_and(|target| m.fns[target].block_declaration)
            || m.closures.parameter_tdz.contains(&sym)
            || (declaration.is_none()
                && (flags.is_block_scoped()
                    || flags.is_const_variable()
                    || flags.is_catch_variable()
                    || flags.is_class()));
        let konst = flags.is_const_variable();
        let decl_end = m.closures.decl_ends.get(&sym).copied().unwrap_or(u32::MAX);
        let b = if owner == 0
            && scoping.symbol_scope_id(sym) == root
            && linked.is_none_or(|m| !m.graph.is_commonjs(m.id))
            && eval.is_none_or(|eval| {
                eval.host_script
                    || (eval.realm_variables
                        && !lexical
                        && !m.is_strict(0)
                        && eval
                            .direct
                            .as_ref()
                            .is_none_or(|direct| !direct.bindings.contains(&sym)))
            }) {
            Binding::Global {
                name: linked.map_or_else(
                    || format!("g_{}_{}", sanitize(scoping.symbol_name(sym)), sym.index()),
                    |module| crate::modules::global_name(module.id, sym),
                ),
                lexical,
                konst,
                decl_end,
            }
        } else {
            Binding::Local {
                owner,
                lexical,
                konst,
                decl_end,
            }
        };
        m.bindings.insert(sym, b);
    }

    if let Some(direct) = eval.and_then(|entry| entry.direct.as_ref()) {
        m.closures.cells.extend(direct.bindings.iter().copied());
        m.closures
            .control_flow_tdz
            .extend(direct.bindings.iter().copied());
        m.closures.materialized.extend(
            direct
                .bindings
                .iter()
                .filter_map(|symbol| m.closures.declarations.get(symbol).copied()),
        );
        m.closures.var_initializers.extend(
            direct
                .bindings
                .iter()
                .copied()
                .filter(|symbol| m.closures.declarations.contains_key(symbol)),
        );
        let inherited_uses: Vec<_> = c
            .uses
            .iter()
            .flat_map(|&(user, symbol, _)| {
                direct
                    .conditional
                    .get(&symbol)
                    .into_iter()
                    .flat_map(move |binding| {
                        binding
                            .outer_slots
                            .iter()
                            .copied()
                            .chain(binding.fallback)
                            .map(move |outer| (user, outer, Use::Value))
                    })
            })
            .collect();
        c.uses.extend(inherited_uses);
    }
    for sym in m
        .direct_eval_sites
        .values()
        .flat_map(|site| site.symbols(scoping))
    {
        if matches!(m.bindings.get(&sym), Some(Binding::Local { .. })) {
            m.closures.cells.insert(sym);
        }
        if m.closures.declarations.contains_key(&sym) {
            m.closures.var_initializers.insert(sym);
        }
    }
    m.plan_dynamic_parameters(&c.local_calls);
    m.plan_eval_variables(&c.eval_calls, &c.eval_references, &mut c.uses);

    for (index, f) in m.fns.iter().enumerate() {
        if let Some(params) = f.node.params() {
            for param in &params.items {
                for id in param.pattern.get_binding_identifiers() {
                    if let Some(&target) = m.closures.declarations.get(&id.symbol_id.get().unwrap())
                    {
                        m.closures.materialized.insert(target);
                    }
                }
            }
        }
        if (f.takes_argument_vector(scoping) || f.is_generator()) && f.declaration {
            m.closures.materialized.insert(index);
        }
        if f.owns_arguments() {
            let params = f.node.params().unwrap();
            if !scoping.scope_flags(f.scope).is_strict_mode() && patterns::simple_parameters(params)
            {
                for p in &params.items {
                    for id in p.pattern.get_binding_identifiers() {
                        m.closures.cells.insert(id.symbol_id.get().unwrap());
                    }
                }
            }
        }
    }

    m.closures.var_initializers.extend(c.var_inits);
    // A var initializer writes the declaration's slot even when no identifier
    // reference reads it afterward.
    m.closures.materialized.extend(
        m.closures
            .var_initializers
            .iter()
            .filter_map(|symbol| m.closures.declarations.get(symbol).copied()),
    );

    // A direct call to a capturing declaration passes its function object as
    // the hidden environment argument. Such a call can itself make its caller
    // capture a declaration, so propagate until no new captures are found.
    loop {
        let mut changed = false;
        for &(user, sym, usage) in &c.uses {
            if let Some(&target) = m.closures.declarations.get(&sym) {
                if !m.fns[target].block_declaration
                    && !m.fns[target].takes_argument_vector(scoping)
                    && !m.fns[target].is_generator()
                    && !m.closures.var_initializers.contains(&sym)
                    && !scoping.symbol_is_mutated(sym)
                {
                    match usage {
                        Use::Typeof => continue,
                        Use::Call
                            if user == target
                                || (m.fns[target].captures.is_empty() && !m.is_commonjs()) =>
                        {
                            continue;
                        }
                        _ => {}
                    }
                }
                m.closures.materialized.insert(target);
            }
            let Some(owner) = m.bindings.get(&sym).and_then(Binding::owner) else {
                continue;
            };
            let mut child = user;
            while child != owner {
                debug_assert_ne!(child, 0, "resolved local must be in an enclosing function");
                if !m.fns[child].captures.contains(&sym) {
                    m.fns[child].captures.push(sym);
                    changed = true;
                }
                if !m.closures.self_names.contains_key(&sym) {
                    m.closures.cells.insert(sym);
                }
                child = m.fns[child].parent;
            }
        }
        if !changed {
            break;
        }
    }

    // Preserve the source-level Error.stack diagnostics until that flow
    // can consume the backend's TDZ proofs. Storage selection never reads
    // this set.
    for creator in &m.fns {
        for &sym in &creator.captures {
            let Binding::Local {
                owner,
                lexical: true,
                decl_end,
                ..
            } = m.bindings[&sym]
            else {
                continue;
            };
            if creator.parent == owner
                && (creator.declaration
                    || creator.node.span().start < decl_end
                    || scoping.symbol_is_mutated(sym)
                    || m.fns[owner].separate_parameters.contains(&sym))
            {
                m.closures.capture_tdz_diagnostics.insert(sym);
            }
        }
    }

    for f in &mut m.fns {
        f.captures.sort_by_key(|sym| sym.index());
    }
    if let Some(linked) = linked {
        for f in m.fns.iter_mut().skip(1) {
            f.symbol = format!("mod{}.{}", linked.id, f.symbol);
        }
        m.closures.materialized.extend(
            linked
                .exports
                .iter()
                .filter_map(|sym| m.closures.declarations.get(sym).copied()),
        );
    }
    m.has_dynamic_constructor = m.detects_dynamic_constructor(program)
        || m.scoping
            .root_unresolved_references()
            .contains_key("Function");
    m.has_eval = eval_script::references_eval(program, scoping);
    if m.exposes_script_bindings() || eval.is_some() {
        m.closures
            .materialized
            .extend(m.closures.declarations.iter().filter_map(|(sym, &target)| {
                matches!(m.bindings.get(sym), Some(Binding::Global { .. })).then_some(target)
            }));
    }
    if m.is_commonjs() {
        m.closures
            .materialized
            .extend(m.closures.declarations.values().copied());
    }
    // Unmaterialized declarations need no storage at all.
    m.bindings.retain(|sym, _| {
        m.closures
            .declarations
            .get(sym)
            .is_none_or(|f| m.closures.materialized.contains(f))
    });
    Ok(m)
}

impl<'a> Collector<'a, '_> {
    fn mark_direct(&mut self, stmts: &[Statement<'_>]) {
        for s in stmts {
            if let Some(f) = modules::hoistable(s) {
                self.direct_decls.insert(f.span.start);
            }
        }
    }

    fn record(&mut self, id: &IdentifierReference<'a>, usage: Use) {
        let id = self.alloc(id);
        let Some(reference) = id
            .reference_id
            .get()
            .map(|r| self.scoping.get_reference(r))
            .filter(|reference| reference.is_value())
        else {
            return;
        };
        if self.may_have_eval {
            let scope = self
                .scopes
                .last()
                .copied()
                .unwrap_or(self.fns[self.owner].scope);
            self.eval_references.push(eval_variables::Reference {
                name: id.name.as_str(),
                span: id.span,
                scope,
                function: self.owner,
            });
        }
        if let Some(sym) = reference.symbol_id() {
            let binding = self
                .class_stack
                .iter()
                .rev()
                .find_map(|scope| (scope.source_name == Some(sym)).then_some(scope.name));
            if let Some(binding) = binding {
                self.closures.classes.names.insert(id.span.start, binding);
            }
            self.uses.push((self.owner, binding.unwrap_or(sym), usage));
            if id.name == "arguments"
                && self
                    .scoping
                    .symbol_flags(sym)
                    .is_function_scoped_declaration()
                && !self.scoping.symbol_flags(sym).is_function()
                && let Some(f) = self.fns.iter_mut().find(|f| {
                    f.scope == self.scoping.symbol_scope_id(sym)
                        && matches!(f.node, FunctionNode::Ordinary(_))
                })
                && !f.node.params().unwrap().items.iter().any(|p| {
                    p.pattern
                        .any_binding_identifiers(&mut |id| id.symbol_id.get() == Some(sym))
                })
            {
                f.uses_arguments = true;
                f.arguments_var = Some(sym);
                self.var_inits.insert(sym);
            }
        } else if id.name == "arguments" {
            let mut owner = self.owner;
            while matches!(self.fns[owner].node, FunctionNode::Arrow(_)) {
                owner = self.fns[owner].parent;
            }
            if owner != 0 {
                let mut user = self.owner;
                loop {
                    self.fns[user].uses_arguments = true;
                    if user == owner {
                        break;
                    }
                    user = self.fns[user].parent;
                }
            }
        }
    }
}

impl<'a> Visit<'a> for Collector<'a, '_> {
    fn enter_scope(&mut self, _: ScopeFlags, id: &std::cell::Cell<Option<ScopeId>>) {
        self.scopes.push(id.get().expect("semantic scope"));
    }

    fn leave_scope(&mut self) {
        self.scopes.pop();
    }

    fn visit_function(&mut self, f: &Function<'a>, flags: ScopeFlags) {
        let f = self.alloc(f);
        let Some(body) = &f.body else {
            if let Some(scope) = f.scope_id.get() {
                self.erased_scopes.insert(scope);
            }
            return;
        };
        let declaration = f.r#type == FunctionType::FunctionDeclaration && f.id.is_some();
        let block_declaration = declaration && !self.direct_decls.contains(&f.span.start);
        if block_declaration
            && !f.generator
            && !f.r#async
            && !self.closures.legacy.contains_key(&f.span.start)
            && !self
                .scoping
                .scope_flags(self.fns[self.owner].scope)
                .is_strict_mode()
        {
            self.error = unsupported(f.span, "function declarations inside blocks");
            return;
        }
        let scope = f.scope_id.get().expect("semantic ran");
        let index = self.fns.len();
        let id = self.closures.declaration_symbol(f);
        let name = f.id.as_ref().map_or("", |id| id.name.as_str());
        let symbol = if declaration {
            let sym = id.expect("named declaration");
            let symbol = format!("tsjs_{}_{}", sanitize(name), sym.index());
            if block_declaration {
                self.closures.materialized.insert(index);
                self.closures.control_flow_tdz.insert(sym);
            }
            if let Some(previous) = self.closures.declarations.insert(sym, index) {
                self.fns[previous].symbol = format!("{symbol}_shadowed{index}");
            }
            symbol
        } else {
            self.closures.expressions.insert(f.span.start, index);
            format!("tsjs_closure.{index}")
        };
        let self_name = id.filter(|_| !declaration);
        if let Some(sym) = self_name {
            self.closures.self_names.insert(sym, index);
        }
        self.fns.push(FnInfo {
            node: FunctionNode::Ordinary(f),
            scope,
            symbol,
            name,
            parent: self.owner,
            declaration,
            block_declaration,
            self_name,
            captures: vec![],
            uses_this: false,
            uses_arguments: false,
            arguments_var: None,
            separate_parameters: Vec::new(),
            method_source: self.method_sources.get(&f.span.start).copied(),
            class: self
                .class_methods
                .get(&f.span.start)
                .copied()
                .unwrap_or_default(),
        });
        self.mark_direct(&body.statements);
        let outer = std::mem::replace(&mut self.owner, index);
        walk::walk_function(self, f, flags);
        self.owner = outer;
    }

    fn visit_arrow_function_expression(&mut self, f: &ArrowFunctionExpression<'a>) {
        let f = self.alloc(f);
        let index = self.fns.len();
        self.closures.expressions.insert(f.span.start, index);
        self.fns.push(FnInfo {
            node: FunctionNode::Arrow(f),
            scope: f.scope_id.get().expect("semantic ran"),
            symbol: format!("tsjs_closure.{index}"),
            name: "",
            parent: self.owner,
            declaration: false,
            block_declaration: false,
            self_name: None,
            captures: vec![],
            uses_this: false,
            uses_arguments: false,
            arguments_var: None,
            separate_parameters: Vec::new(),
            method_source: None,
            class: ClassContext::default(),
        });
        if let ArrowFunctionBody::FunctionBody(body) = &f.body {
            self.mark_direct(&body.statements);
        }
        let outer = std::mem::replace(&mut self.owner, index);
        walk::walk_arrow_function_expression(self, f);
        self.owner = outer;
    }

    fn visit_object_property(&mut self, property: &ObjectProperty<'a>) {
        if (property.method || property.kind != PropertyKind::Init)
            && let Expression::FunctionExpression(f) = &property.value
        {
            self.method_sources.insert(f.span.start, property.span);
        }
        walk::walk_object_property(self, property);
    }

    fn visit_class(&mut self, class: &Class<'a>) {
        self.collect_class(class);
    }

    fn visit_private_identifier(&mut self, id: &PrivateIdentifier<'a>) {
        self.record_private_identifier(id);
    }

    fn visit_this_expression(&mut self, _: &ThisExpression) {
        self.mark_lexical_context(|f| f.uses_this = true);
    }

    fn visit_super(&mut self, _: &Super) {
        self.mark_lexical_context(|f| {
            f.uses_this = true;
            f.class.home = true;
        });
    }

    fn visit_new_target(&mut self, _: &NewTarget) {
        self.mark_lexical_context(|f| f.class.new_target = true);
    }

    fn visit_ts_enum_declaration(&mut self, declaration: &TSEnumDeclaration<'a>) {
        if !declaration.declare {
            self.error = unsupported(declaration.span, "TypeScript runtime enum declarations");
        } else if let Some(symbol) = declaration.id.symbol_id.get()
            && self
                .scoping
                .get_resolved_references(symbol)
                .any(|r| r.is_value())
        {
            self.error = unsupported(
                declaration.span,
                "runtime references to an ambient TypeScript enum",
            );
        }
    }

    fn visit_variable_declaration(&mut self, d: &VariableDeclaration<'a>) {
        if d.declare {
            self.error = unsupported(d.span, "ambient (`declare`) variables");
            return;
        }
        for item in &d.declarations {
            let item = self.alloc(item);
            if let Some(init) = &item.init {
                dynamic_calls::record_initializers(&item.id, init, &mut self.initializers);
            }
            if matches!(
                d.kind,
                VariableDeclarationKind::Using | VariableDeclarationKind::AwaitUsing
            ) {
                for id in item.id.get_binding_identifiers() {
                    self.closures
                        .using_bindings
                        .insert(id.symbol_id.get().unwrap());
                }
            }
        }
        if d.kind == VariableDeclarationKind::Var {
            for item in &d.declarations {
                if item.init.is_some() {
                    for id in item.id.get_binding_identifiers() {
                        self.var_inits.insert(id.symbol_id.get().unwrap());
                    }
                }
            }
        }
        walk::walk_variable_declaration(self, d);
    }

    fn visit_switch_statement(&mut self, node: &SwitchStatement<'a>) {
        for case in &node.cases {
            for stmt in &case.consequent {
                match stmt {
                    Statement::VariableDeclaration(decl) if decl.kind.is_lexical() => {
                        for item in &decl.declarations {
                            for id in item.id.get_binding_identifiers() {
                                self.closures
                                    .control_flow_tdz
                                    .insert(id.symbol_id.get().unwrap());
                            }
                        }
                    }
                    Statement::ClassDeclaration(class) if let Some(id) = &class.id => {
                        self.closures
                            .control_flow_tdz
                            .insert(id.symbol_id.get().unwrap());
                    }
                    _ => {}
                }
            }
        }
        walk::walk_switch_statement(self, node);
    }

    fn visit_for_in_statement(&mut self, node: &ForInStatement<'a>) {
        walk::walk_for_in_statement(self, node);
        if let ForStatementLeft::VariableDeclaration(declaration) = &node.left
            && declaration.kind != VariableDeclarationKind::Var
        {
            for id in declaration.declarations[0].id.get_binding_identifiers() {
                self.closures
                    .decl_ends
                    .insert(id.symbol_id.get().unwrap(), node.right.span().end);
            }
        }
    }

    fn visit_for_of_statement(&mut self, node: &ForOfStatement<'a>) {
        walk::walk_for_of_statement(self, node);
        if let ForStatementLeft::VariableDeclaration(declaration) = &node.left
            && declaration.kind != VariableDeclarationKind::Var
        {
            for id in declaration.declarations[0].id.get_binding_identifiers() {
                self.closures
                    .decl_ends
                    .insert(id.symbol_id.get().unwrap(), node.right.span().end);
            }
        }
    }

    fn visit_variable_declarator(&mut self, d: &VariableDeclarator<'a>) {
        for id in d.id.get_binding_identifiers() {
            let sym = id.symbol_id.get().unwrap();
            self.closures.decl_ends.entry(sym).or_insert(d.span.end);
        }
        walk::walk_variable_declarator(self, d);
    }

    fn visit_formal_parameters(&mut self, params: &FormalParameters<'a>) {
        if !patterns::simple_parameters(params) {
            let patterns = params
                .items
                .iter()
                .map(|p| &p.pattern)
                .chain(params.rest.iter().map(|rest| &rest.rest.argument));
            for pattern in patterns {
                for id in pattern.get_binding_identifiers() {
                    let sym = id.symbol_id.get().unwrap();
                    self.closures.parameter_tdz.insert(sym);
                    self.closures.decl_ends.insert(sym, params.span.end);
                    // Parameter and body references can share an oxc symbol.
                    // Open a distinct body cell after parameter initialization.
                    if !self.scoping.symbol_redeclarations(sym).is_empty()
                        && patterns::has_parameter_expressions(params)
                    {
                        self.fns[self.owner].separate_parameters.push(sym);
                        self.closures.cells.insert(sym);
                        self.var_inits.insert(sym);
                    }
                }
            }
        }
        walk::walk_formal_parameters(self, params);
    }

    fn visit_catch_parameter(&mut self, param: &CatchParameter<'a>) {
        if let BindingPattern::BindingIdentifier(id) = &param.pattern {
            self.simple_catches.insert(id.symbol_id.get().unwrap());
        }
        for id in param.pattern.get_binding_identifiers() {
            self.closures
                .decl_ends
                .insert(id.symbol_id.get().unwrap(), param.span.end);
        }
        walk::walk_catch_parameter(self, param);
    }

    fn visit_identifier_reference(&mut self, id: &IdentifierReference<'a>) {
        self.record(id, Use::Value);
    }

    fn visit_call_expression(&mut self, c: &CallExpression<'a>) {
        let callee = unwrap(&c.callee);
        if matches!(callee, Expression::Super(_)) {
            self.mark_lexical_context(|f| {
                f.class.super_call = true;
                f.class.new_target = true;
                f.uses_this = true;
            });
            self.visit_arguments(&c.arguments);
        } else if let Expression::Identifier(id) = callee {
            if !c.optional && !c.arguments.is_empty() && !iterators::has_spread(&c.arguments) {
                self.local_calls.push(self.alloc(c));
            }
            if id.name == "eval" && !c.optional && !c.arguments.is_empty() {
                self.record_eval_call(c.span);
                self.eval_calls.push(self.alloc(c));
            }
            self.record(
                id,
                if c.optional || iterators::has_spread(&c.arguments) {
                    Use::Value
                } else {
                    Use::Call
                },
            );
            self.visit_arguments(&c.arguments);
        } else {
            if matches!(
                callee,
                Expression::FunctionExpression(_) | Expression::ArrowFunctionExpression(_)
            ) && !c.optional
                && !iterators::has_spread(&c.arguments)
            {
                self.closures.immediate.insert(callee.span().start);
            }
            walk::walk_call_expression(self, c);
        }
    }

    fn visit_unary_expression(&mut self, u: &UnaryExpression<'a>) {
        if u.operator == UnaryOperator::Typeof
            && let Expression::Identifier(id) = unwrap(&u.argument)
        {
            self.record(id, Use::Typeof);
        } else {
            walk::walk_unary_expression(self, u);
        }
    }
}

impl<'a> Collector<'a, '_> {
    fn record_eval_call(&mut self, span: Span) {
        let owner = self.owner;
        let scope = self
            .scopes
            .last()
            .copied()
            .filter(|scope| {
                self.scoping
                    .scope_ancestors(*scope)
                    .any(|s| s == self.fns[owner].scope)
            })
            .unwrap_or(self.fns[owner].scope);
        let mut site = direct_eval::DirectSite::new(
            self.scoping,
            &self.fns,
            owner,
            scope,
            self.commonjs_goal,
            self.eval_context,
            (span.start, &self.simple_catches),
        );
        for class in self.class_stack.iter().rev() {
            if let Some(symbol) = class.source_name {
                site.remap(self.scoping.symbol_name(symbol), symbol, class.name);
            }
            for name in &class.private_names {
                site.add_private(name, class.brand);
            }
        }
        for (name, &brand) in &self.external_privates {
            site.add_private(name, brand);
        }
        self.uses.extend(
            site.symbols(self.scoping)
                .map(|sym| (owner, sym, Use::Value)),
        );
        self.mark_lexical_context(|function| {
            function.uses_this = true;
            function.class.new_target |= site.context.new_target;
            function.class.home |= site.context.super_property;
            function.class.super_call |= site.context.super_call;
            function.uses_arguments |= site.context.ordinary;
        });
        self.direct_eval_sites.insert(span.start, site);
    }

    fn mark_lexical_context(&mut self, mark: impl Fn(&mut FnInfo<'a>)) {
        let mut owner = self.owner;
        loop {
            mark(&mut self.fns[owner]);
            if !self.fns[owner].lexical_function() {
                break;
            }
            owner = self.fns[owner].parent;
        }
    }
}
