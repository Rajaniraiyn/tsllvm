//! Propagate closure captures through lexical parents and direct calls.

use super::*;

type BindingUse = (usize, SymbolId);

#[derive(Default)]
struct Calls {
    deferred: HashMap<usize, Vec<BindingUse>>,
    ready: Vec<BindingUse>,
}

pub(super) fn propagate(module: &mut Module<'_, '_>, uses: Vec<(usize, SymbolId, Use)>) {
    let mut calls = Calls::default();
    let commonjs = module.is_commonjs();
    for (user, symbol, usage) in uses {
        if let Some(&target) = module.closures.declarations.get(&symbol) {
            let callee = &module.fns[target];
            if !callee.block_declaration
                && !callee.takes_argument_vector(module.scoping)
                && !callee.is_generator()
                && !module.closures.var_initializers.contains(&symbol)
                && !module.scoping.symbol_is_mutated(symbol)
            {
                match usage {
                    Use::Typeof => continue,
                    Use::Call if user == target => continue,
                    Use::Call if !commonjs && callee.captures.is_empty() => {
                        // Resolve direct uses after collecting environments
                        // and materialized function identities.
                        calls
                            .deferred
                            .entry(target)
                            .or_default()
                            .push((user, symbol));
                        continue;
                    }
                    _ => {}
                }
            }
            module.closures.materialized.insert(target);
        }
        calls.capture(module, user, symbol);
    }
    if module.tracks_stack_sites {
        for target in &module.closures.materialized {
            if let Some(waiting) = calls.deferred.remove(target) {
                calls.ready.extend(waiting);
            }
        }
    }
    while let Some((user, symbol)) = calls.ready.pop() {
        calls.capture(module, user, symbol);
    }
}

impl Calls {
    fn capture(&mut self, module: &mut Module<'_, '_>, user: usize, symbol: SymbolId) {
        let Some(owner) = module.bindings.get(&symbol).and_then(Binding::owner) else {
            return;
        };
        let mut child = user;
        while child != owner {
            debug_assert_ne!(child, 0, "resolved local must be in an enclosing function");
            let function = &mut module.fns[child];
            if function.captures.contains(&symbol) {
                // The previous insertion also visited the enclosing functions.
                break;
            }
            if function.captures.is_empty()
                && let Some(waiting) = self.deferred.remove(&child)
            {
                module.closures.materialized.insert(child);
                self.ready.extend(waiting);
            }
            function.captures.push(symbol);
            if !module.closures.self_names.contains_key(&symbol) {
                module.closures.cells.insert(symbol);
            }
            child = function.parent;
        }
    }
}
