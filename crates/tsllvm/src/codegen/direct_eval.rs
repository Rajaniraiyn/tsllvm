//! The caller's environment and execution context for a direct eval.

use std::collections::{BTreeMap, BTreeSet};

use oxc_ast_visit::{Visit, walk};
use oxc_syntax::{node::NodeId, scope::ScopeId, symbol::SymbolFlags};

use super::*;

#[derive(Clone, Copy)]
enum CallerBinding {
    Symbol(SymbolId),
    Arguments,
}

#[derive(Clone, Copy, Default)]
pub(super) struct EvalContext {
    pub(super) ordinary: bool,
    pub(super) new_target: bool,
    pub(super) super_property: bool,
    pub(super) super_call: bool,
    class_initializer: bool,
}

pub(super) struct DirectSite {
    visible: BTreeMap<String, CallerBinding>,
    variable_scope: ScopeId,
    lexical_conflicts: BTreeSet<String>,
    private_brands: BTreeMap<String, SymbolId>,
    pub(super) strict: bool,
    pub(super) context: EvalContext,
}

impl DirectSite {
    pub(super) fn new(
        scoping: &Scoping,
        functions: &[FnInfo<'_>],
        mut owner: usize,
        scope: ScopeId,
        commonjs: bool,
    ) -> Self {
        let variable_scope = functions[owner].scope;
        while functions[owner].lexical_function() {
            owner = functions[owner].parent;
        }
        let function = &functions[owner];
        let ordinary = matches!(function.node, FunctionNode::Ordinary(_));
        let class_initializer = matches!(
            function.node,
            FunctionNode::Field(_) | FunctionNode::StaticBlock(_)
        );
        let context = EvalContext {
            ordinary,
            class_initializer,
            new_target: ordinary || class_initializer || commonjs,
            super_property: function.method_source.is_some() || class_initializer,
            super_call: function.class.derived,
        };
        let mut visible = BTreeMap::new();
        let mut lexical_conflicts = BTreeSet::new();
        let mut within_var_scope = true;
        for current in scoping.scope_ancestors(scope) {
            for (name, &symbol) in scoping.get_bindings(current) {
                let name = name.as_str();
                let flags = scoping.symbol_flags(symbol);
                if within_var_scope
                    && (current != variable_scope || flags.is_block_scoped() || flags.is_class())
                {
                    lexical_conflicts.insert(name.to_owned());
                }
                visible
                    .entry(name.to_owned())
                    .or_insert(CallerBinding::Symbol(symbol));
            }
            if ordinary && current == function.scope {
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
            private_brands: BTreeMap::new(),
            strict: scoping.scope_flags(scope).is_strict_mode(),
            context,
        }
    }

    pub(super) fn symbols(&self) -> impl Iterator<Item = SymbolId> + '_ {
        self.visible
            .values()
            .filter_map(|binding| match binding {
                CallerBinding::Symbol(symbol) => Some(*symbol),
                CallerBinding::Arguments => None,
            })
            .chain(self.private_brands.values().copied())
    }

    pub(super) fn remap(&mut self, name: &str, source: SymbolId, target: SymbolId) {
        let binding = self
            .visible
            .entry(name.into())
            .or_insert(CallerBinding::Symbol(source));
        if matches!(*binding, CallerBinding::Symbol(symbol) if symbol == source) {
            *binding = CallerBinding::Symbol(target);
        }
    }

    pub(super) fn add_private(&mut self, name: &str, brand: SymbolId) {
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

pub(super) struct DirectEntry {
    pub(super) bindings: Vec<SymbolId>,
    sources: Vec<CallerBinding>,
    derived: bool,
    pub(super) private_brands: HashMap<String, SymbolId>,
}

impl DirectEntry {
    pub(super) fn signature(&self, info: &FnInfo<'_>, signature: &mut Vec<String>) {
        signature
            .extend((0..self.bindings.len()).map(|index| format!("%eval_slot{index}: !dyn.ref")));
        for (used, param, ty) in self.context_parameters(info) {
            if used {
                signature.push(format!("{param}: {ty}"));
            }
        }
    }

    fn context_parameters(&self, info: &FnInfo<'_>) -> [(bool, &'static str, &'static str); 4] {
        let (receiver, receiver_type) = if self.derived {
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
    ) -> (Vec<String>, Vec<&'static str>) {
        let mut values = Vec::new();
        for source in &self.sources {
            let slot = match *source {
                CallerBinding::Symbol(sym) => g.slot(sym),
                CallerBinding::Arguments => {
                    g.arguments.clone().expect("direct eval arguments cell")
                }
            };
            values.push(slot);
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
        (values, types)
    }

    pub(super) fn prepare(
        g: &mut FnGen<'_, '_, '_>,
        site: &DirectSite,
        scoping: &mut Scoping,
        span: Span,
        realm_variables: bool,
        private_names: &BTreeMap<u32, String>,
    ) -> Result<Option<Self>> {
        let mut entry = Self {
            bindings: vec![],
            sources: vec![],
            derived: site.context.super_call,
            private_brands: HashMap::new(),
        };
        let root = scoping.root_scope_id();
        for name in private_names.values() {
            if entry.private_brands.contains_key(name) {
                continue;
            }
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
            let mut vars: Vec<_> = scoping
                .get_bindings(root)
                .iter()
                .filter_map(|(name, &symbol)| {
                    let flags = scoping.symbol_flags(symbol);
                    (flags.is_function_scoped_declaration() || flags.is_function())
                        .then_some((name.as_str().to_owned(), symbol))
                })
                .collect();
            vars.sort_unstable_by_key(|(_, symbol)| symbol.index());
            for (name, symbol) in vars {
                if site.lexical_conflicts.contains(&name) {
                    g.throw_error(
                        "SyntaxError",
                        &format!("Identifier '{name}' has already been declared"),
                    );
                    return Ok(None);
                }
                let Some(source) = site
                    .visible
                    .get(&name)
                    .copied()
                    .filter(|source| match source {
                        CallerBinding::Symbol(symbol) => {
                            g.m.scoping.symbol_scope_id(*symbol) == site.variable_scope
                        }
                        CallerBinding::Arguments => g.m.fns[g.idx].owns_arguments(),
                    })
                else {
                    if realm_variables {
                        continue;
                    }
                    return unsupported(span, "direct eval introducing a new sloppy var binding");
                };
                entry.bindings.push(symbol);
                entry.sources.push(source);
            }
        }

        let names: Vec<_> = scoping
            .root_unresolved_references()
            .iter()
            .filter_map(|(name, refs)| {
                site.visible
                    .get(name.as_str())
                    .map(|source| (name.as_str().to_owned(), refs.to_vec(), *source))
            })
            .collect();
        for (name, references, source) in names {
            let flags = match source {
                CallerBinding::Arguments => SymbolFlags::FunctionScopedVariable,
                CallerBinding::Symbol(symbol) => match g.m.bindings.get(&symbol) {
                    Some(
                        Binding::Local { lexical, konst, .. }
                        | Binding::Global { lexical, konst, .. },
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
                        return unsupported(span, "a named function's self binding in direct eval");
                    }
                    None => return unsupported(span, "an imported binding in direct eval"),
                },
            };
            let name = name.as_str().into();
            let symbol = scoping.create_symbol(Span::default(), name, flags, root, NodeId::ROOT);
            scoping.add_binding(root, name, symbol);
            for reference in references {
                scoping.delete_root_unresolved_reference(name, reference);
                scoping.get_reference_mut(reference).set_symbol_id(symbol);
                scoping.add_resolved_reference(symbol, reference);
            }
            entry.bindings.push(symbol);
            entry.sources.push(source);
        }
        Ok(Some(entry))
    }

    pub(super) fn prepare_module(&self, module: &mut Module<'_, '_>) {
        module.fns[0].class.derived = self.derived;
    }

    pub(super) fn connect_bindings(&self, body: usize, compiler: &mut FnGen<'_, '_, '_>) {
        for (&symbol, &source) in self.bindings.iter().zip(&self.sources) {
            let outside = match source {
                CallerBinding::Symbol(symbol) => compiler.binding_flow(symbol),
                CallerBinding::Arguments => Flow::Arguments(compiler.arguments_owner()),
            };
            let inside = Flow::Binding(body, symbol);
            compiler.flow.connect(outside.clone(), inside.clone());
            compiler.flow.connect(inside, outside);
        }
    }
}
