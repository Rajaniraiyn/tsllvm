//! Bindings that come into existence only when a sloppy direct eval runs.

use std::collections::{BTreeMap, BTreeSet, HashSet};

use oxc_allocator::Allocator;
use oxc_ast_visit::{Visit, walk};
use oxc_span::SourceType;
use oxc_syntax::scope::{ScopeFlags, ScopeId};

use super::*;
use dynamic_function::source_arguments::StaticArgument;

#[derive(Default)]
pub(in crate::codegen) struct EvalVariables {
    pub(in crate::codegen) owned: HashSet<SymbolId>,
    refs: HashMap<u32, Vec<SymbolId>>,
}

pub(in crate::codegen) struct Reference<'a> {
    pub(in crate::codegen) name: &'a str,
    pub(in crate::codegen) scope: ScopeId,
    pub(in crate::codegen) span: Span,
    pub(in crate::codegen) function: usize,
}

pub(super) fn var_names(scoping: &Scoping) -> Vec<(String, SymbolId)> {
    let mut names: Vec<_> = scoping
        .get_bindings(scoping.root_scope_id())
        .iter()
        .filter_map(|(name, &symbol)| {
            let flags = scoping.symbol_flags(symbol);
            (flags.is_function_scoped_declaration() || flags.is_function())
                .then_some((name.as_str().to_owned(), symbol))
        })
        .collect();
    names.sort_unstable_by_key(|(_, symbol)| symbol.index());
    names
}

pub(super) fn nested_var_names<'a>(
    program: &'a Program<'a>,
    names: &mut BTreeSet<String>,
    scoping: &Scoping,
    outside: &BTreeMap<String, Vec<u16>>,
    depth: usize,
) {
    use dynamic_function::SourceCandidate;

    #[derive(Default)]
    struct Sites<'a> {
        calls: Vec<(&'a CallExpression<'a>, Option<ScopeId>)>,
        initializers: HashMap<SymbolId, &'a Expression<'a>>,
        scopes: Vec<Option<ScopeId>>,
    }

    impl<'a> Visit<'a> for Sites<'a> {
        fn enter_scope(&mut self, _: ScopeFlags, id: &std::cell::Cell<Option<ScopeId>>) {
            self.scopes.push(id.get());
        }

        fn leave_scope(&mut self) {
            self.scopes.pop();
        }

        fn visit_function(&mut self, _: &Function<'a>, _: ScopeFlags) {}

        fn visit_arrow_function_expression(&mut self, _: &ArrowFunctionExpression<'a>) {}

        fn visit_class(&mut self, _: &Class<'a>) {}

        fn visit_variable_declarator(&mut self, decl: &VariableDeclarator<'a>) {
            let decl = self.alloc(decl);
            if let BindingPattern::BindingIdentifier(id) = &decl.id
                && let Some(init) = &decl.init
                && let Some(symbol) = id.symbol_id.get()
            {
                self.initializers.insert(symbol, init);
            }
            walk::walk_variable_declarator(self, decl);
        }

        fn visit_call_expression(&mut self, call: &CallExpression<'a>) {
            if !call.optional
                && matches!(unwrap(&call.callee), Expression::Identifier(id) if id.name == "eval")
            {
                self.calls
                    .push((self.alloc(call), self.scopes.last().copied().flatten()));
            }
            walk::walk_call_expression(self, call);
        }
    }

    if depth >= 64 {
        return;
    }
    let mut sites = Sites::default();
    sites.visit_program(program);
    let resolve = |id: &IdentifierReference<'a>| {
        let symbol = scoping.get_reference(id.reference_id.get()?).symbol_id();
        if let Some(symbol) = symbol {
            sites
                .initializers
                .get(&symbol)
                .copied()
                .map(SourceCandidate::Expression)
        } else if let Some(units) = outside.get(id.name.as_str()) {
            Some(SourceCandidate::String(units.clone()))
        } else {
            (id.name == "undefined").then_some(SourceCandidate::Undefined)
        }
    };
    for (call, scope) in sites.calls {
        let candidate = dynamic_function::infer_argument_values(&call.arguments, Some(1), &resolve)
            .and_then(|values| values.into_iter().next());
        let Some(StaticArgument::String(text)) = candidate else {
            continue;
        };
        let Ok(source) = String::from_utf16(&text) else {
            continue;
        };
        let mut visible = outside.clone();
        let mut seen = HashSet::new();
        for scope in scoping.scope_ancestors(scope.unwrap_or_else(|| scoping.root_scope_id())) {
            for (name, symbol) in scoping.get_bindings(scope) {
                if seen.insert(name.as_str()) {
                    let candidate = sites
                        .initializers
                        .get(symbol)
                        .and_then(|init| dynamic_function::infer_string(init, 0, &resolve))
                        .flatten();
                    if let Some(units) = candidate {
                        visible.insert(name.as_str().to_owned(), units);
                    } else {
                        visible.remove(name.as_str());
                    }
                }
            }
        }
        let allocator = Allocator::default();
        let parsed = crate::parse::parse_as(&allocator, &source, SourceType::script());
        if parsed.fatal_error {
            continue;
        }
        let semantic = crate::parse::analyze(&parsed);
        let scoping = semantic.semantic.scoping();
        if scoping
            .scope_flags(scoping.root_scope_id())
            .is_strict_mode()
        {
            continue;
        }
        let legacy = annex_b::prepare(&parsed.program, scoping);
        names.extend(
            var_names(legacy.as_ref().map_or(scoping, |legacy| &legacy.scoping))
                .into_iter()
                .map(|(name, _)| name),
        );
        nested_var_names(&parsed.program, names, scoping, &visible, depth + 1);
    }
}

impl Module<'_, '_> {
    pub(in crate::codegen) fn plan_eval_variables(
        &mut self,
        calls: &[&CallExpression<'_>],
        references: &[Reference<'_>],
        uses: &mut Vec<(usize, SymbolId, closures::Use)>,
    ) {
        let mut pending = BTreeMap::new();
        for call in calls {
            let site = &self.direct_eval_sites[&call.span.start];
            if site.strict || !self.eval_reference(&call.callee, 0) {
                continue;
            }
            if site.owner == 0 && self.script_goal && !self.is_commonjs() && !self.commonjs_goal {
                continue;
            }
            let source =
                if let Some(argument) = call.arguments.first().and_then(Argument::as_expression) {
                    self.string_candidate(argument, 0)
                } else {
                    self.static_argument_values(&call.arguments, Some(1))
                        .and_then(|values| match values.into_iter().next()? {
                            StaticArgument::String(units) => Some(Some(units)),
                            _ => None,
                        })
                };
            let Some(Some(units)) = source else {
                continue;
            };
            let Ok(source) = String::from_utf16(&units) else {
                continue;
            };
            let allocator = Allocator::default();
            let parsed = crate::parse::parse_as(&allocator, &source, SourceType::script());
            if parsed.fatal_error {
                continue;
            }
            let semantic = crate::parse::analyze(&parsed);
            let scoping = semantic.semantic.scoping();
            if scoping
                .scope_flags(scoping.root_scope_id())
                .is_strict_mode()
            {
                continue;
            }
            let legacy = annex_b::prepare(&parsed.program, scoping);
            let vars = var_names(legacy.as_ref().map_or(scoping, |legacy| &legacy.scoping));
            if vars
                .iter()
                .any(|(name, _)| site.lexical_conflicts.contains(name))
            {
                continue;
            }
            let mut names = vars.into_iter().map(|(name, _)| name).collect();
            nested_var_names(
                &parsed.program,
                &mut names,
                scoping,
                &site.source_candidates(self),
                0,
            );
            for name in names {
                if site.lexical_conflicts.contains(&name) {
                    continue;
                }
                if site.variable_binding(self.scoping, &name).is_none() {
                    pending.insert((site.variable_scope, site.in_parameters, name), site.owner);
                }
            }
        }

        let mut by_scope: HashMap<(ScopeId, bool), BTreeMap<String, SymbolId>> = HashMap::new();
        let first = self.scoping.symbols_len() + self.closures.classes.bindings.len();
        for (offset, ((scope, parameters, name), owner)) in pending.into_iter().enumerate() {
            let symbol = SymbolId::new(first + offset);
            self.bindings.insert(
                symbol,
                Binding::Local {
                    owner,
                    lexical: false,
                    konst: false,
                    decl_end: 0,
                },
            );
            self.closures.cells.insert(symbol);
            self.eval_variables.owned.insert(symbol);
            by_scope
                .entry((scope, parameters))
                .or_default()
                .insert(name, symbol);
        }
        if by_scope.is_empty() {
            return;
        }

        let scopes_for = |scope, name: &str, position| {
            let mut symbols = Vec::new();
            for scope in self.scoping.scope_ancestors(scope) {
                let function = self.fns.iter().find(|function| function.scope == scope);
                let parameters = function
                    .and_then(direct::parameters_end)
                    .filter(|&end| position < end);
                if parameters.is_none() {
                    symbols.extend(
                        by_scope
                            .get(&(scope, false))
                            .and_then(|vars| vars.get(name))
                            .copied(),
                    );
                }
                if self
                    .scoping
                    .get_binding(scope, name.into())
                    .is_some_and(|symbol| {
                        parameters.is_none_or(|end| self.scoping.symbol_span(symbol).start < end)
                    })
                {
                    break;
                }
                symbols.extend(
                    by_scope
                        .get(&(scope, true))
                        .and_then(|vars| vars.get(name))
                        .copied(),
                );
                if name == "arguments"
                    && function
                        .is_some_and(|function| matches!(function.node, FunctionNode::Ordinary(_)))
                {
                    break;
                }
            }
            symbols
        };
        for reference in references {
            let symbols = scopes_for(reference.scope, reference.name, reference.span.start);
            if !symbols.is_empty() {
                uses.extend(
                    symbols
                        .iter()
                        .map(|&symbol| (reference.function, symbol, closures::Use::Value)),
                );
                self.eval_variables
                    .refs
                    .insert(reference.span.start, symbols);
            }
        }
        let slots = by_scope
            .values()
            .flat_map(|names| names.keys())
            .collect::<BTreeSet<_>>();
        for (&span, site) in &mut self.direct_eval_sites {
            if let Some(owned) = by_scope.get(&(site.variable_scope, site.in_parameters)) {
                site.own_vars.clone_from(owned);
            }
            for name in &slots {
                let symbols = scopes_for(site.scope, name, span);
                if !symbols.is_empty() {
                    uses.extend(
                        symbols
                            .iter()
                            .map(|&symbol| (site.owner, symbol, closures::Use::Value)),
                    );
                    site.possible_vars.insert((*name).clone(), symbols);
                }
            }
        }
    }
}

#[derive(Default)]
pub(in crate::codegen) struct ReferencePlan {
    entries: Vec<(SymbolId, String, String)>,
    fallback: Fallback,
}

#[derive(Clone, Copy, Default)]
pub(in crate::codegen) enum Fallback {
    #[default]
    Original,
    Realm,
    Binding(SymbolId),
}

impl ReferencePlan {
    pub(in crate::codegen) fn dispatch(
        &self,
        g: &mut FnGen<'_, '_, '_>,
        present: impl Fn(&mut FnGen<'_, '_, '_>, SymbolId, &str) -> Result<String>,
        absent: impl FnOnce(&mut FnGen<'_, '_, '_>, Fallback) -> Result<String>,
    ) -> Result<String> {
        fn branch(
            g: &mut FnGen<'_, '_, '_>,
            entries: &[(SymbolId, String, String)],
            present: &impl Fn(&mut FnGen<'_, '_, '_>, SymbolId, &str) -> Result<String>,
            absent: impl FnOnce(&mut FnGen<'_, '_, '_>) -> Result<String>,
        ) -> Result<String> {
            let Some(((symbol, test, value), outer)) = entries.split_first() else {
                return absent(g);
            };
            g.guarded_value(
                test,
                |g| present(g, *symbol, value),
                |g| branch(g, outer, present, absent),
            )
        }
        branch(g, &self.entries, &present, |g| absent(g, self.fallback))
    }
}

impl FnGen<'_, '_, '_> {
    fn borrowed_condition(
        &self,
        id: &IdentifierReference<'_>,
    ) -> Option<(SymbolId, &direct::ConditionalBinding)> {
        let symbol = self.symbol(id)?;
        let binding = self
            .m
            .eval_entry
            .as_ref()?
            .direct
            .as_ref()?
            .conditional
            .get(&symbol)?;
        Some((symbol, binding))
    }

    pub(in crate::codegen) fn has_eval_reference(&self, id: &IdentifierReference<'_>) -> bool {
        self.m.eval_variables.refs.contains_key(&id.span.start)
            || self.borrowed_condition(id).is_some()
    }

    pub(in crate::codegen) fn prepare_eval_reference(
        &mut self,
        id: &IdentifierReference<'_>,
    ) -> ReferencePlan {
        let mut plan = ReferencePlan::default();
        if let Some(symbols) = self.m.eval_variables.refs.get(&id.span.start) {
            for &symbol in symbols {
                let candidate = self.eval_binding_candidate(symbol);
                plan.entries.push(candidate);
            }
        }
        if let Some((symbol, binding)) = self.borrowed_condition(id) {
            let fallback = binding.fallback;
            let outer_slots = binding.outer_slots.clone();
            plan.fallback = fallback.map_or(Fallback::Realm, Fallback::Binding);
            plan.entries.push(self.eval_binding_candidate(symbol));
            for outer in outer_slots {
                plan.entries.push(self.eval_binding_candidate(outer));
            }
        }
        plan
    }

    pub(super) fn prepare_eval_assignment(
        &mut self,
        id: &IdentifierReference<'_>,
    ) -> ReferencePlan {
        let mut plan = self.prepare_eval_reference(id);
        let symbol = self.symbol(id);
        let name = id.name.as_str();
        if matches!(plan.fallback, Fallback::Original)
            && (symbol.is_some_and(|symbol| self.m.is_realm_variable(symbol))
                || (symbol.is_none()
                    && self.script_global(id).is_none()
                    && (self.m.script_goal || self.resolves_realm_globals())
                    && name != "arguments"
                    && !(self.m.is_commonjs() && graph::commonjs::PARAMS.contains(&name))
                    && (!is_host_global(name) || realm_binding(name))))
        {
            plan.fallback = Fallback::Realm;
        }
        plan
    }

    pub(in crate::codegen) fn write_ident_with(
        &mut self,
        id: &IdentifierReference<'_>,
        evaluate: impl FnOnce(&mut Self) -> Result<String>,
    ) -> Result<String> {
        if !self.m.script_goal && !self.m.host_script() {
            let value = evaluate(self)?;
            self.write_ident(id, &value)?;
            return Ok(value);
        }
        let plan = self.prepare_eval_assignment(id);
        // A right-hand side can change the realm while the reference is live.
        let reference = if matches!(plan.fallback, Fallback::Realm) {
            Some(plan.dispatch(
                self,
                |g, _, _| Ok(g.undefined()),
                |g, _| Ok(g.resolve_eval_global(id.name.as_str())),
            )?)
        } else {
            None
        };
        let value = evaluate(self)?;
        self.store_ident(id, &value, &plan, reference.as_deref())?;
        Ok(value)
    }

    pub(in crate::codegen) fn write_ident(
        &mut self,
        id: &IdentifierReference<'_>,
        value: &str,
    ) -> Result<()> {
        let plan = self.prepare_eval_assignment(id);
        self.store_ident(id, value, &plan, None)
    }

    fn store_ident(
        &mut self,
        id: &IdentifierReference<'_>,
        value: &str,
        plan: &ReferencePlan,
        reference: Option<&str>,
    ) -> Result<()> {
        plan.dispatch(
            self,
            |g, symbol, _| {
                g.store_binding(symbol, value);
                Ok(value.into())
            },
            |g, fallback| {
                match fallback {
                    Fallback::Realm => g.store_eval_global(id.name.as_str(), value, reference),
                    Fallback::Binding(symbol) => g.write_named_binding(symbol, id, value),
                    Fallback::Original => g.write_ident_base(id, value)?,
                }
                Ok(value.into())
            },
        )?;
        Ok(())
    }

    fn eval_binding_candidate(&mut self, symbol: SymbolId) -> (SymbolId, String, String) {
        let value = self.load_binding(symbol);
        let present = self.op(format!(
            "{dyn_op_binding_present} {value}",
            dyn_op_binding_present = crate::dyn_ops::DynOp::BindingPresent
        ));
        (symbol, present, value)
    }

    pub(super) fn instantiate_eval_binding(&mut self, symbol: SymbolId) {
        let (_, present, _) = self.eval_binding_candidate(symbol);
        let initialize = self.block();
        let done = self.block();
        self.term(format!("cf.cond_br {present}, {done}, {initialize}"));
        self.start(&initialize);
        let undefined = self.undefined();
        self.store_binding(symbol, &undefined);
        self.jump(&done);
        self.start(&done);
    }
}
