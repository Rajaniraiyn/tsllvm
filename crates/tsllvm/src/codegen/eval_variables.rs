//! Bindings that come into existence only when a sloppy direct eval runs.

use std::collections::{BTreeMap, BTreeSet, HashSet};

use oxc_allocator::Allocator;
use oxc_span::SourceType;
use oxc_syntax::scope::ScopeId;

use super::*;

#[derive(Default)]
pub(super) struct EvalVariables {
    pub(super) owned: HashSet<SymbolId>,
    refs: HashMap<u32, Vec<SymbolId>>,
}

pub(super) struct Reference<'a> {
    pub(super) name: &'a str,
    pub(super) scope: ScopeId,
    pub(super) span: Span,
    pub(super) function: usize,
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

impl Module<'_, '_> {
    pub(super) fn plan_eval_variables(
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
                    self.static_source_string(argument, 0)
                } else {
                    self.static_argument_values(&call.arguments, Some(1))
                        .and_then(|values| values.into_iter().next())
                };
            let Some(Some(units)) = source else {
                continue;
            };
            let Ok(source) = String::from_utf16(&units) else {
                continue;
            };
            let allocator = Allocator::default();
            let parsed = crate::parse_as(&allocator, &source, SourceType::script());
            if parsed.fatal_error {
                continue;
            }
            let semantic = crate::analyze(&parsed);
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
            for (name, _) in vars {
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
                    .and_then(direct_eval::parameters_end)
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
pub(super) struct ReferencePlan {
    entries: Vec<(SymbolId, String, String)>,
    fallback: Fallback,
}

#[derive(Clone, Copy, Default)]
pub(super) enum Fallback {
    #[default]
    Original,
    Realm,
    Binding(SymbolId),
}

impl ReferencePlan {
    pub(super) fn dispatch(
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
    ) -> Option<(SymbolId, &direct_eval::ConditionalBinding)> {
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

    pub(super) fn has_eval_reference(&self, id: &IdentifierReference<'_>) -> bool {
        self.m.eval_variables.refs.contains_key(&id.span.start)
            || self.borrowed_condition(id).is_some()
    }

    pub(super) fn prepare_eval_reference(&mut self, id: &IdentifierReference<'_>) -> ReferencePlan {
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
                    && self.resolves_realm_globals()
                    && name != "arguments"
                    && !(self.m.is_commonjs() && commonjs::PARAMS.contains(&name))
                    && (!is_host_global(name) || intrinsics::realm_binding(name))))
        {
            plan.fallback = Fallback::Realm;
        }
        plan
    }

    fn eval_binding_candidate(&mut self, symbol: SymbolId) -> (SymbolId, String, String) {
        let value = self.load_binding(symbol);
        let present = self.op(format!("dyn.binding.present {value}"));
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
