//! Binding storage and access: slots, cells, identifier reads and writes, and TDZ checks.

use super::*;

impl FnGen<'_, '_, '_> {
    // The frontend validates which exception payloads can reach a catch
    // before backend SSA facts are available. Preserve its diagnostic model
    // while emitting the actual TDZ checks independently.
    pub(super) fn tdz_exception_is_observable(&self, sym: SymbolId, use_start: u32) -> bool {
        if self.m.closures.control_flow_tdz.contains(&sym) {
            return true;
        }
        match self.m.bindings[&sym] {
            Binding::Local {
                owner, decl_end, ..
            } if owner == self.idx => use_start < decl_end,
            Binding::Local { .. } => self.m.closures.capture_tdz_diagnostics.contains(&sym),
            Binding::Global { decl_end, .. } => self.idx != 0 || use_start < decl_end,
            _ => true,
        }
    }

    pub(super) fn binding_may_have_tdz(&self, sym: SymbolId) -> bool {
        match self.m.bindings[&sym] {
            Binding::Local { lexical, .. } | Binding::Global { lexical, .. } => lexical,
            Binding::ClassName { .. } => true,
            Binding::SelfName { .. } => false,
        }
    }

    pub(super) fn symbol(&self, id: &IdentifierReference<'_>) -> Option<SymbolId> {
        self.m.symbol(id)
    }

    pub(super) fn slot(&mut self, sym: SymbolId) -> String {
        if self.m.host_lexical(sym) {
            let name = mlir_str(self.m.scoping.symbol_name(sym).as_bytes());
            return self.op(format!(
                "{dyn_op_test262_lexical_ref} {name}",
                dyn_op_test262_lexical_ref = crate::dyn_ops::DynOp::Test262LexicalRef
            ));
        }
        match &self.m.bindings[&sym] {
            Binding::Global { name, .. } => self.op(format!(
                "{dyn_op_global_ref} @{name}",
                dyn_op_global_ref = crate::dyn_ops::DynOp::GlobalRef
            )),
            _ => self.locals[&sym].clone(),
        }
    }

    pub(super) fn open_cell(&mut self, sym: SymbolId, value: &str) {
        let cell = self.op(format!(
            "{dyn_op_cell} {value}",
            dyn_op_cell = crate::dyn_ops::DynOp::Cell
        ));
        self.locals.insert(sym, cell);
        self.flow
            .connect(self.value_flow(value), self.binding_flow(sym));
    }

    pub(super) fn load_binding(&mut self, sym: SymbolId) -> String {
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
            self.op(format!(
                "{dyn_op_load} {slot}",
                dyn_op_load = crate::dyn_ops::DynOp::Load
            ))
        };
        let source = self
            .reaching_stores
            .get(&sym)
            .cloned()
            .unwrap_or_else(|| self.binding_flow(sym));
        self.flow.connect(source, self.value_flow(&value));
        value
    }

    pub(super) fn store_binding(&mut self, sym: SymbolId, value: &str) {
        if self.m.host_lexical(sym) {
            self.store_host_lexical(sym, value);
            return;
        }
        if let Some(name) = self.eval_global_name(sym) {
            self.assign_eval_global(&name, value);
            return;
        }
        let slot = self.slot(sym);
        self.line(format!(
            "{dyn_op_store} {value}, {slot}",
            dyn_op_store = crate::dyn_ops::DynOp::Store
        ));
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

    pub(super) fn check_init(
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
            "{dyn_op_check_init} {value}, {}{diagnostic}",
            mlir_str(name.as_bytes()),
            dyn_op_check_init = crate::dyn_ops::DynOp::CheckInit
        ));
        self.check_tdz_exception(&result, may_throw);
        self.flow
            .connect(self.value_flow(value), self.value_flow(&result));
        result
    }

    pub(super) fn read_ident(&mut self, id: &IdentifierReference<'_>) -> Result<String> {
        let plan = self.prepare_eval_reference(id);
        self.read_ident_reference(id, &plan)
    }

    fn read_ident_reference(
        &mut self,
        id: &IdentifierReference<'_>,
        plan: &eval::variables::ReferencePlan,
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

    pub(super) fn has_realm_binding(&self, name: &str) -> bool {
        realm_binding(name) || (self.m.test262_host && name == "$262")
    }

    pub(super) fn read_ident_base(&mut self, id: &IdentifierReference<'_>) -> Result<String> {
        if self.symbol(id).is_none()
            && self.m.is_commonjs()
            && graph::commonjs::PARAMS.contains(&id.name.as_str())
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

    pub(super) fn read_named_binding(
        &mut self,
        sym: SymbolId,
        id: &IdentifierReference<'_>,
    ) -> String {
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

    pub(super) fn write_ident_base(
        &mut self,
        id: &IdentifierReference<'_>,
        value: &str,
    ) -> Result<()> {
        if self.symbol(id).is_none()
            && self.m.is_commonjs()
            && graph::commonjs::PARAMS.contains(&id.name.as_str())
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

    pub(super) fn write_named_binding(
        &mut self,
        sym: SymbolId,
        id: &IdentifierReference<'_>,
        value: &str,
    ) {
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

    pub(super) fn strict(&self) -> bool {
        self.strict_class != 0 || self.m.is_strict(self.idx)
    }

    pub(super) fn reset_lexical(&mut self, id: &BindingIdentifier<'_>) {
        self.reset_binding(id.symbol_id.get().expect("semantic ran"));
    }

    pub(super) fn reset_binding(&mut self, sym: SymbolId) {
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
}
