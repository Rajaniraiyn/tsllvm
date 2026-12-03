//! The caller's environment and execution context for a direct eval.

use std::collections::{BTreeMap, BTreeSet, HashSet};

use oxc_ast_visit::{Visit, walk};
use oxc_syntax::{node::NodeId, scope::ScopeId, symbol::SymbolFlags};

use super::*;

#[derive(Clone, Copy)]
pub(super) enum CallerBinding {
    Symbol(SymbolId),
    Arguments,
}

#[derive(Clone, Copy, Default)]
pub(in crate::codegen) struct EvalContext {
    pub(in crate::codegen) ordinary: bool,
    pub(in crate::codegen) new_target: bool,
    pub(in crate::codegen) super_property: bool,
    pub(in crate::codegen) super_call: bool,
    class_initializer: bool,
    commonjs_wrapper: bool,
}

pub(in crate::codegen) struct DirectSite {
    visible: BTreeMap<String, CallerBinding>,
    pub(super) variable_scope: ScopeId,
    pub(super) lexical_conflicts: BTreeSet<String>,
    pub(super) scope: ScopeId,
    pub(super) owner: usize,
    pub(super) in_parameters: bool,
    pub(super) possible_vars: BTreeMap<String, Vec<SymbolId>>,
    pub(super) own_vars: BTreeMap<String, SymbolId>,
    function_scope: ScopeId,
    parameters_end: Option<u32>,
    inherited_root: bool,
    inherited_variables: BTreeMap<String, SymbolId>,
    private_brands: BTreeMap<String, SymbolId>,
    catch_names: BTreeSet<String>,
    pub(super) strict: bool,
    pub(in crate::codegen) context: EvalContext,
}

pub(super) fn parameters_end(function: &FnInfo<'_>) -> Option<u32> {
    function
        .node
        .params()
        .filter(|params| patterns::has_parameter_expressions(params))
        .map(|params| params.span.end)
}

impl DirectSite {
    pub(super) fn has_lexical_binding(&self, name: &str) -> bool {
        self.visible.contains_key(name)
    }

    pub(super) fn source_candidates(&self, module: &Module<'_, '_>) -> BTreeMap<String, Vec<u16>> {
        self.visible
            .keys()
            .filter_map(|name| {
                let CallerBinding::Symbol(symbol) = self.borrowable_name(module, name)? else {
                    return None;
                };
                Some((name.clone(), module.binding_source_candidate(symbol)?))
            })
            .collect()
    }

    pub(in crate::codegen) fn new(
        scoping: &Scoping,
        functions: &[FnInfo<'_>],
        mut owner: usize,
        scope: ScopeId,
        commonjs: bool,
        inherited: Option<&DirectEntry>,
        site: (u32, &HashSet<SymbolId>),
    ) -> Self {
        let (position, simple_catches) = site;
        let variable_scope = functions[owner].scope;
        let caller = owner;
        let parameters_end = parameters_end(&functions[caller]);
        let in_parameters = parameters_end.is_some_and(|end| position < end);
        while functions[owner].lexical_function() {
            owner = functions[owner].parent;
        }
        let function = &functions[owner];
        let ordinary = matches!(function.node, FunctionNode::Ordinary(_));
        let commonjs_wrapper = commonjs && matches!(function.node, FunctionNode::Script);
        let class_initializer = matches!(
            function.node,
            FunctionNode::Field(_) | FunctionNode::StaticBlock(_)
        );
        let default_context = EvalContext {
            ordinary,
            class_initializer,
            new_target: ordinary || class_initializer || commonjs_wrapper,
            super_property: function.method_source.is_some() || class_initializer,
            super_call: function.class.derived,
            commonjs_wrapper,
        };
        let inherited = inherited.filter(|_| matches!(function.node, FunctionNode::Script));
        let context = inherited.map_or(default_context, |entry| entry.context);
        let inherited_root = inherited.is_some() && variable_scope == function.scope;
        let mut visible = BTreeMap::new();
        let inherited = inherited.filter(|_| inherited_root);
        let mut lexical_conflicts =
            inherited.map_or_else(BTreeSet::new, |entry| entry.lexical_conflicts.clone());
        let mut catch_names =
            inherited.map_or_else(BTreeSet::new, |entry| entry.catch_names.clone());
        let mut within_var_scope = true;
        for current in scoping.scope_ancestors(scope) {
            let parameters = functions
                .iter()
                .find(|function| function.scope == current)
                .and_then(self::parameters_end)
                .filter(|&end| position < end);
            for (name, &symbol) in scoping.get_bindings(current) {
                let name = name.as_str();
                let flags = scoping.symbol_flags(symbol);
                if !flags.intersects(SymbolFlags::Value | SymbolFlags::Import) {
                    continue;
                }
                if parameters.is_some_and(|end| scoping.symbol_span(symbol).start >= end) {
                    continue;
                }
                if within_var_scope && simple_catches.contains(&symbol) {
                    catch_names.insert(name.to_owned());
                } else if within_var_scope
                    && !inherited.is_some_and(|entry| entry.bindings.contains(&symbol))
                    && (current != variable_scope
                        || in_parameters
                        || flags.is_block_scoped()
                        || flags.is_class())
                {
                    lexical_conflicts.insert(name.to_owned());
                }
                visible
                    .entry(name.to_owned())
                    .or_insert(CallerBinding::Symbol(symbol));
            }
            if context.ordinary && current == function.scope {
                visible
                    .entry("arguments".into())
                    .or_insert(CallerBinding::Arguments);
            }
            within_var_scope &= current != variable_scope;
        }
        Self {
            visible,
            variable_scope,
            lexical_conflicts,
            scope,
            owner: caller,
            in_parameters,
            possible_vars: BTreeMap::new(),
            own_vars: BTreeMap::new(),
            function_scope: function.scope,
            parameters_end,
            inherited_root,
            inherited_variables: inherited
                .map_or_else(BTreeMap::new, |entry| entry.variable_targets.clone()),
            private_brands: BTreeMap::new(),
            catch_names,
            strict: scoping.scope_flags(scope).is_strict_mode(),
            context,
        }
    }

    pub(in crate::codegen) fn symbols(&self, scoping: &Scoping) -> impl Iterator<Item = SymbolId> {
        self.visible
            .values()
            .filter_map(|binding| match binding {
                CallerBinding::Symbol(symbol) => Some(*symbol),
                CallerBinding::Arguments => None,
            })
            .chain(self.private_brands.values().copied())
            .chain(self.inherited_variables.values().copied())
            .chain(self.catch_names.iter().filter_map(|name| {
                match self.variable_binding(scoping, name)? {
                    CallerBinding::Symbol(symbol) => Some(symbol),
                    CallerBinding::Arguments => None,
                }
            }))
    }

    pub(super) fn variable_binding(&self, scoping: &Scoping, name: &str) -> Option<CallerBinding> {
        if self.inherited_root {
            return self
                .inherited_variables
                .get(name)
                .copied()
                .map(CallerBinding::Symbol);
        }
        let source = if self.catch_names.contains(name) {
            scoping
                .get_binding(self.variable_scope, name.into())
                .map(CallerBinding::Symbol)
                .or_else(|| {
                    (name == "arguments" && self.context.ordinary)
                        .then_some(CallerBinding::Arguments)
                })
        } else {
            self.visible.get(name).copied()
        };
        source.filter(|source| match *source {
            CallerBinding::Symbol(symbol) => {
                symbol.index() < scoping.symbols_len()
                    && scoping.symbol_scope_id(symbol) == self.variable_scope
                    && !scoping
                        .symbol_flags(symbol)
                        .contains(SymbolFlags::FunctionExpression)
                    && self.parameters_end.is_none_or(|end| {
                        self.in_parameters
                            || scoping.symbol_span(symbol).start >= end
                            || scoping
                                .symbol_redeclarations(symbol)
                                .iter()
                                .any(|decl| decl.span.start >= end)
                    })
            }
            CallerBinding::Arguments => {
                self.variable_scope == self.function_scope
                    && (self.in_parameters || self.parameters_end.is_none())
            }
        })
    }

    fn borrowable_name(&self, module: &Module<'_, '_>, name: &str) -> Option<CallerBinding> {
        self.visible.get(name).copied().filter(|source| {
            !matches!(*source, CallerBinding::Symbol(symbol) if module.is_realm_variable(symbol))
        })
    }

    fn visible_slots(
        &self,
        module: &Module<'_, '_>,
        name: &str,
    ) -> (Vec<SymbolId>, Option<CallerBinding>) {
        let mut slots = self.possible_vars.get(name).cloned().unwrap_or_default();
        let fallback = self.borrowable_name(module, name);
        let Some(CallerBinding::Symbol(symbol)) = fallback else {
            return (slots, fallback);
        };
        let Some(condition) = module
            .eval_entry
            .as_ref()
            .and_then(|entry| entry.direct.as_ref())
            .and_then(|direct| direct.conditional.get(&symbol))
        else {
            return (slots, fallback);
        };
        slots.push(symbol);
        slots.extend(condition.outer_slots.iter().copied());
        (slots, condition.fallback.map(CallerBinding::Symbol))
    }

    pub(in crate::codegen) fn remap(&mut self, name: &str, source: SymbolId, target: SymbolId) {
        let binding = self
            .visible
            .entry(name.into())
            .or_insert(CallerBinding::Symbol(source));
        if matches!(*binding, CallerBinding::Symbol(symbol) if symbol == source) {
            *binding = CallerBinding::Symbol(target);
        }
    }

    pub(in crate::codegen) fn add_private(&mut self, name: &str, brand: SymbolId) {
        self.private_brands.entry(name.into()).or_insert(brand);
    }

    // Parse as a Script even when the caller is a method or constructor.
    // Only syntax that inherits the caller's execution context is validated
    // using evidence from the call site.
    pub(super) fn syntax<'a>(&self, program: &'a Program<'a>) -> EvalSyntax {
        struct PrivateNames<'s>(&'s mut BTreeMap<u32, String>);

        impl<'a> Visit<'a> for PrivateNames<'_> {
            fn visit_private_identifier(&mut self, id: &PrivateIdentifier<'a>) {
                self.0.insert(id.span.start, id.name.as_str().to_owned());
            }
        }

        let mut syntax = EvalSyntax::default();
        syntax.visit_program(program);
        syntax.context = self.context;
        if !self.private_brands.is_empty() {
            PrivateNames(&mut syntax.private_names).visit_program(program);
        }
        syntax
            .private_names
            .retain(|_, name| self.private_brands.contains_key(name));
        syntax
    }
}

#[derive(Default)]
pub(super) struct EvalSyntax {
    context: EvalContext,
    new_targets: BTreeSet<u32>,
    super_properties: BTreeSet<u32>,
    super_calls: BTreeSet<u32>,
    arguments: bool,
    pub(super) private_names: BTreeMap<u32, String>,
}

impl EvalSyntax {
    pub(super) fn allows(&self, diagnostic: &str, start: u32) -> bool {
        (self.context.new_target
            && self.new_targets.contains(&start)
            && (diagnostic.starts_with("new.target is only allowed")
                || diagnostic == "Unexpected new.target expression"))
            || (self.context.super_property
                && self.super_properties.contains(&start)
                && diagnostic.starts_with("'super' can only be referenced"))
            || (self.context.super_call
                && self.super_calls.contains(&start)
                && diagnostic.starts_with("Super calls are not permitted"))
            || (self.private_names.contains_key(&start)
                && (diagnostic.starts_with("Private field '#")
                    || diagnostic.starts_with("Private identifier '#")))
    }

    pub(super) fn forbidden_arguments(&self) -> bool {
        self.context.class_initializer && self.arguments
    }

    pub(super) fn uses_wrapper_arguments(&self) -> bool {
        self.context.commonjs_wrapper && self.arguments
    }
}

impl<'a> Visit<'a> for EvalSyntax {
    fn visit_function(&mut self, _: &Function<'a>, _: oxc_syntax::scope::ScopeFlags) {}
    fn visit_class(&mut self, class: &Class<'a>) {
        if let Some(heritage) = &class.heritage {
            self.visit_expression(&heritage.expression);
        }
        for element in &class.body.body {
            if let Some(key) = element.property_key()
                && key.is_computed()
            {
                self.visit_property_key(key);
            }
        }
    }

    fn visit_new_target(&mut self, node: &NewTarget) {
        self.new_targets.insert(node.span.start);
    }

    fn visit_super(&mut self, node: &Super) {
        self.super_properties.insert(node.span.start);
    }

    fn visit_call_expression(&mut self, node: &CallExpression<'a>) {
        if matches!(unwrap(&node.callee), Expression::Super(_)) {
            self.super_calls.insert(node.span.start);
            self.visit_arguments(&node.arguments);
        } else {
            walk::walk_call_expression(self, node);
        }
    }

    fn visit_identifier_reference(&mut self, id: &IdentifierReference<'a>) {
        self.arguments |= id.name == "arguments";
    }
}

pub(in crate::codegen) struct DirectEntry {
    pub(in crate::codegen) bindings: Vec<SymbolId>,
    sources: Vec<CallerBinding>,
    pub(super) context: EvalContext,
    pub(in crate::codegen) private_brands: HashMap<String, SymbolId>,
    pub(in crate::codegen) conditional: HashMap<SymbolId, ConditionalBinding>,
    pub(super) declarations: Vec<SymbolId>,
    pub(super) self_names: HashSet<SymbolId>,
    pub(in crate::codegen) hoist_targets: HashMap<SymbolId, SymbolId>,
    pub(in crate::codegen) source_candidates: HashMap<SymbolId, dynamic_function::calls::Candidate>,
    variable_targets: BTreeMap<String, SymbolId>,
    lexical_conflicts: BTreeSet<String>,
    borrowed_presence: HashSet<SymbolId>,
    catch_names: BTreeSet<String>,
}

pub(in crate::codegen) struct ConditionalBinding {
    pub(in crate::codegen) outer_slots: Vec<SymbolId>,
    pub(in crate::codegen) fallback: Option<SymbolId>,
}

impl DirectEntry {
    fn borrow(&mut self, symbol: SymbolId, source: CallerBinding) {
        self.bindings.push(symbol);
        self.sources.push(source);
    }

    fn synthetic_binding(
        &mut self,
        scoping: &mut Scoping,
        name: &str,
        flags: SymbolFlags,
        source: CallerBinding,
    ) -> SymbolId {
        let symbol = scoping.create_symbol(
            Span::default(),
            name.into(),
            flags,
            scoping.root_scope_id(),
            NodeId::ROOT,
        );
        self.borrow(symbol, source);
        symbol
    }

    fn capture_flags(
        g: &FnGen<'_, '_, '_>,
        source: CallerBinding,
        span: Span,
    ) -> Result<SymbolFlags> {
        let CallerBinding::Symbol(symbol) = source else {
            return Ok(SymbolFlags::FunctionScopedVariable);
        };
        Ok(match g.m.bindings.get(&symbol) {
            Some(
                Binding::Local { lexical, konst, .. } | Binding::Global { lexical, konst, .. },
            ) => {
                if *konst {
                    SymbolFlags::BlockScopedVariable | SymbolFlags::ConstVariable
                } else if *lexical {
                    SymbolFlags::BlockScopedVariable
                } else {
                    SymbolFlags::FunctionScopedVariable
                }
            }
            Some(Binding::ClassName { .. }) => {
                SymbolFlags::BlockScopedVariable | SymbolFlags::ConstVariable
            }
            Some(Binding::SelfName { .. }) => {
                SymbolFlags::BlockScopedVariable | SymbolFlags::ConstVariable
            }
            None if g
                .m
                .linked
                .is_some_and(|linked| linked.imports.contains_key(&symbol)) =>
            {
                SymbolFlags::BlockScopedVariable | SymbolFlags::ConstVariable
            }
            None => {
                return unsupported(
                    span,
                    "a caller binding without native storage in direct eval",
                );
            }
        })
    }

    fn borrow_conditional(
        &mut self,
        scoping: &mut Scoping,
        symbol: SymbolId,
        slots: &[SymbolId],
        fallback: Option<(CallerBinding, SymbolFlags)>,
    ) {
        self.borrow(symbol, CallerBinding::Symbol(slots[0]));
        let outer_slots = slots[1..]
            .iter()
            .map(|&outer| {
                self.synthetic_binding(
                    scoping,
                    "",
                    SymbolFlags::FunctionScopedVariable,
                    CallerBinding::Symbol(outer),
                )
            })
            .collect();
        let fallback =
            fallback.map(|(source, flags)| self.synthetic_binding(scoping, "", flags, source));
        self.conditional.insert(
            symbol,
            ConditionalBinding {
                outer_slots,
                fallback,
            },
        );
    }

    pub(in crate::codegen) fn signature(&self, info: &FnInfo<'_>, signature: &mut Vec<String>) {
        signature
            .extend((0..self.bindings.len()).map(|index| format!("%eval_slot{index}: !dyn.ref")));
        for (used, param, ty) in self.context_parameters(info) {
            if used {
                signature.push(format!("{param}: {ty}"));
            }
        }
    }

    fn context_parameters(&self, info: &FnInfo<'_>) -> [(bool, &'static str, &'static str); 4] {
        let (receiver, receiver_type) = if self.context.super_call {
            ("%lexthis", "!dyn.ref")
        } else {
            ("%receiver", "!dyn.value")
        };
        [
            (info.uses_this, receiver, receiver_type),
            (info.class.new_target, "%new_target", "!dyn.value"),
            (info.class.home, "%home", "!dyn.value"),
            (info.class.super_call, "%ctor", "!dyn.value"),
        ]
    }

    pub(super) fn operands(
        &self,
        info: &FnInfo<'_>,
        g: &mut FnGen<'_, '_, '_>,
        body: usize,
        span: Span,
    ) -> Result<(Vec<String>, Vec<&'static str>)> {
        use crate::modules::LinkedBinding;

        let mut values = Vec::new();
        for (&symbol, &source) in self.bindings.iter().zip(&self.sources) {
            let (slot, outside) = match source {
                CallerBinding::Symbol(sym) => {
                    if let Some(import) = g.m.linked.and_then(|linked| linked.imports.get(&sym)) {
                        match import {
                            LinkedBinding::Slot { slot, .. } => {
                                let name = slot.symbol();
                                (
                                    g.op(format!(
                                        "{dyn_op_global_ref} @{name}",
                                        dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef
                                    )),
                                    Flow::Global(name),
                                )
                            }
                            import => {
                                let value = g.read_module_binding(import, span)?;
                                (
                                    g.op(format!(
                                        "{dyn_op_cell} {value}",
                                        dyn_op_cell = crate::dyn_ops::DynOp::Cell
                                    )),
                                    g.value_flow(&value),
                                )
                            }
                        }
                    } else if matches!(g.m.bindings[&sym], Binding::SelfName { .. }) {
                        let value = g.load_binding(sym);
                        (
                            g.op(format!(
                                "{dyn_op_cell} {value}",
                                dyn_op_cell = crate::dyn_ops::DynOp::Cell
                            )),
                            g.binding_flow(sym),
                        )
                    } else {
                        (g.slot(sym), g.binding_flow(sym))
                    }
                }
                CallerBinding::Arguments => (
                    g.arguments.clone().expect("direct eval arguments cell"),
                    Flow::Arguments(g.arguments_owner()),
                ),
            };
            values.push(slot);
            let inside = Flow::Binding(body, symbol);
            g.flow.connect(outside.clone(), inside.clone());
            g.flow.connect(inside, outside);
        }
        let mut types = vec!["!dyn.ref"; values.len()];
        for (used, param, ty) in self.context_parameters(info) {
            if used {
                let value = if param == "%ctor" {
                    g.constructor_value().into()
                } else if param == "%new_target" && g.idx == 0 && g.m.eval_entry.is_none() {
                    g.undefined()
                } else {
                    param.into()
                };
                values.push(value);
                types.push(ty);
            }
        }
        Ok((values, types))
    }

    pub(super) fn prepare(
        g: &mut FnGen<'_, '_, '_>,
        site: &DirectSite,
        scoping: &mut Scoping,
        span: Span,
        realm_variables: bool,
        private_names: &BTreeMap<u32, String>,
        nested: (bool, BTreeSet<String>),
    ) -> Result<Option<Self>> {
        let (inherit_names, nested_vars) = nested;
        let mut entry = Self {
            bindings: vec![],
            sources: vec![],
            context: site.context,
            private_brands: HashMap::new(),
            conditional: HashMap::new(),
            declarations: Vec::new(),
            self_names: HashSet::new(),
            hoist_targets: HashMap::new(),
            source_candidates: HashMap::new(),
            variable_targets: BTreeMap::new(),
            lexical_conflicts: site.lexical_conflicts.clone(),
            borrowed_presence: HashSet::new(),
            catch_names: site.catch_names.clone(),
        };
        let root = scoping.root_scope_id();
        let private_names: BTreeSet<_> = if inherit_names {
            site.private_brands.keys().collect()
        } else {
            private_names.values().collect()
        };
        for name in private_names {
            let brand = site.private_brands[name];
            let hidden = format!("#{name}");
            let symbol = scoping.create_symbol(
                Span::default(),
                hidden.as_str().into(),
                SymbolFlags::FunctionScopedVariable,
                root,
                NodeId::ROOT,
            );
            entry.private_brands.insert(name.clone(), symbol);
            entry.bindings.push(symbol);
            entry.sources.push(CallerBinding::Symbol(brand));
        }
        let strict = scoping.scope_flags(root).is_strict_mode();
        if !strict {
            let vars = variables::var_names(scoping);
            for (name, _) in &vars {
                if site.lexical_conflicts.contains(name) {
                    g.throw_error(
                        "SyntaxError",
                        &format!("Identifier '{name}' has already been declared"),
                    );
                    return Ok(None);
                }
            }
            for (name, symbol) in vars {
                let existing = site.variable_binding(g.m.scoping, &name).filter(|source| {
                    !matches!(*source, CallerBinding::Symbol(symbol) if g.m.is_realm_variable(symbol))
                });
                let needs_instantiation = existing.is_none()
                    || matches!(existing, Some(CallerBinding::Symbol(symbol)) if g.is_conditional_eval_slot(symbol));
                if site.catch_names.contains(&name) {
                    let storage = if realm_variables && existing.is_none() {
                        scoping.create_symbol(
                            Span::default(),
                            name.as_str().into(),
                            SymbolFlags::FunctionScopedVariable,
                            root,
                            NodeId::ROOT,
                        )
                    } else {
                        let Some(source) = existing.or_else(|| {
                            site.own_vars.get(&name).copied().map(CallerBinding::Symbol)
                        }) else {
                            return unsupported(
                                span,
                                "direct eval declaration through an unplanned catch scope",
                            );
                        };
                        let storage = entry.synthetic_binding(
                            scoping,
                            "",
                            SymbolFlags::FunctionScopedVariable,
                            source,
                        );
                        if needs_instantiation {
                            entry.declarations.push(storage);
                        }
                        storage
                    };
                    entry.hoist_targets.insert(symbol, storage);
                    entry.borrow(symbol, site.visible[&name]);
                    continue;
                }
                if let Some(source) = existing {
                    if needs_instantiation && let CallerBinding::Symbol(target) = source {
                        let (mut slots, fallback) = site.visible_slots(g.m, &name);
                        if slots.is_empty() {
                            slots.push(target);
                        } else {
                            slots[0] = target;
                        }
                        let fallback = fallback
                            .map(|source| Ok((source, Self::capture_flags(g, source, span)?)))
                            .transpose()?;
                        entry.borrow_conditional(scoping, symbol, &slots, fallback);
                        entry.declarations.push(symbol);
                    } else {
                        entry.borrow(symbol, source);
                    }
                    continue;
                }
                if realm_variables {
                    continue;
                }
                let (slots, fallback) = site.visible_slots(g.m, &name);
                if !slots
                    .first()
                    .is_some_and(|slot| g.m.bindings[slot].owner() == Some(site.owner))
                {
                    return unsupported(
                        span,
                        "direct eval var declaration in an unplanned variable environment",
                    );
                }
                let fallback = fallback
                    .map(|source| Ok((source, Self::capture_flags(g, source, span)?)))
                    .transpose()?;
                entry.borrow_conditional(scoping, symbol, &slots, fallback);
                entry.declarations.push(symbol);
            }
        }

        let mut names: BTreeMap<_, _> = scoping
            .root_unresolved_references()
            .iter()
            .filter(|(name, _)| {
                site.borrowable_name(g.m, name.as_str()).is_some()
                    || site.possible_vars.contains_key(name.as_str())
            })
            .map(|(name, refs)| (name.as_str().to_owned(), refs.to_vec()))
            .collect();
        if inherit_names {
            for name in site.visible.keys().chain(site.possible_vars.keys()) {
                if scoping.get_binding(root, name.as_str().into()).is_none()
                    && (site.borrowable_name(g.m, name).is_some()
                        || site.possible_vars.contains_key(name))
                {
                    names.entry(name.clone()).or_default();
                }
            }
        }
        for (name, references) in names {
            let (slots, fallback) = site.visible_slots(g.m, &name);
            let key = name.as_str().into();
            let symbol = if !slots.is_empty() {
                let fallback = fallback
                    .map(|source| Ok((source, Self::capture_flags(g, source, span)?)))
                    .transpose()?;
                let symbol = scoping.create_symbol(
                    Span::default(),
                    key,
                    SymbolFlags::FunctionScopedVariable,
                    root,
                    NodeId::ROOT,
                );
                entry.borrow_conditional(scoping, symbol, &slots, fallback);
                symbol
            } else {
                let source = fallback.unwrap();
                entry.synthetic_binding(
                    scoping,
                    &name,
                    Self::capture_flags(g, source, span)?,
                    source,
                )
            };
            scoping.add_binding(root, key, symbol);
            for reference in references {
                scoping.delete_root_unresolved_reference(key, reference);
                scoping.get_reference_mut(reference).set_symbol_id(symbol);
                scoping.add_resolved_reference(symbol, reference);
            }
        }
        if inherit_names && !strict && !realm_variables {
            for name in nested_vars {
                let Some(source) = site
                    .variable_binding(g.m.scoping, &name)
                    .or_else(|| site.own_vars.get(&name).copied().map(CallerBinding::Symbol))
                else {
                    continue;
                };
                let symbol = entry.synthetic_binding(
                    scoping,
                    "",
                    SymbolFlags::FunctionScopedVariable,
                    source,
                );
                if matches!(source, CallerBinding::Symbol(source) if g.is_conditional_eval_slot(source))
                {
                    entry.borrowed_presence.insert(symbol);
                }
                entry.variable_targets.insert(name, symbol);
            }
        }
        for (&symbol, &source) in entry.bindings.iter().zip(&entry.sources) {
            let CallerBinding::Symbol(source) = source else {
                continue;
            };
            if g.m.closures.self_names.contains_key(&source) || g.borrowed_self_name(source) {
                entry.self_names.insert(symbol);
            }
            if let Some(candidate) = g.m.dynamic_binding_candidate(source) {
                entry.source_candidates.insert(symbol, candidate);
            }
        }
        for (&symbol, binding) in &entry.conditional {
            if let Some(candidate) = binding
                .fallback
                .and_then(|slot| entry.source_candidates.get(&slot))
                .cloned()
            {
                entry.source_candidates.entry(symbol).or_insert(candidate);
            }
        }
        Ok(Some(entry))
    }

    pub(super) fn prepare_module(&self, module: &mut Module<'_, '_>) {
        module.fns[0].class.derived = self.context.super_call;
    }
}

impl FnGen<'_, '_, '_> {
    fn is_conditional_eval_slot(&self, symbol: SymbolId) -> bool {
        self.m.eval_variables.owned.contains(&symbol)
            || self
                .m
                .eval_entry
                .as_ref()
                .and_then(|entry| entry.direct.as_ref())
                .is_some_and(|entry| {
                    entry.conditional.contains_key(&symbol)
                        || entry.borrowed_presence.contains(&symbol)
                })
    }

    pub(in crate::codegen) fn borrowed_self_name(&self, symbol: SymbolId) -> bool {
        self.m
            .eval_entry
            .as_ref()
            .and_then(|entry| entry.direct.as_ref())
            .is_some_and(|entry| entry.self_names.contains(&symbol))
    }
}
