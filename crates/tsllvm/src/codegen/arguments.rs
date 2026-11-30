use super::*;

impl FnInfo<'_> {
    pub(super) fn owns_arguments(&self) -> bool {
        self.uses_arguments && matches!(self.node, FunctionNode::Ordinary(_))
    }

    pub(super) fn takes_argument_vector(&self, scoping: &Scoping) -> bool {
        self.owns_arguments()
            || self
                .node
                .params()
                .is_some_and(|params| patterns::observed_rest(params, scoping).is_some())
    }

    pub(super) fn captures_arguments(&self) -> bool {
        self.uses_arguments && matches!(self.node, FunctionNode::Arrow(_))
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn initialize_arguments(&mut self, params: &[(SymbolId, Span)]) {
        let mapped = !self.m.is_strict(self.idx)
            && patterns::simple_parameters(self.m.fns[self.idx].node.params().unwrap());
        let object = self.op(format!("dyn.arguments.new %self, %args, %argc, {mapped}"));
        let flow = self.value_flow(&object);
        self.flow.new_object(flow.clone());
        self.flow.seed(flow.clone(), Fact::ArgumentsObject);
        self.flow
            .connect(flow.clone(), Flow::Arguments(self.arguments_owner()));
        self.flow.write_property(
            None,
            Some(flow.clone()),
            Flow::AllArguments(self.function_id(self.idx)),
        );
        if mapped {
            let function = self.value_flow("%self");
            self.flow
                .seed(function.clone(), Fact::Function(self.function_id(self.idx)));
            self.flow.write_property(Some(b"callee"), None, function);
            for (index, &(sym, _)) in params.iter().enumerate() {
                if !params[index + 1..].iter().any(|&(later, _)| later == sym) {
                    let slot = self.slot(sym);
                    self.line(format!("dyn.arguments.map {object}, {slot}, {index}"));
                    self.flow
                        .write_property(None, Some(flow.clone()), self.binding_flow(sym));
                    self.flow.map_argument(flow.clone(), self.binding_flow(sym));
                }
            }
        }
        self.arguments = Some(self.op(format!("dyn.cell {object}")));
        if let Some(sym) = self.m.fns[self.idx].arguments_var {
            self.store_binding(sym, &object);
        }
    }

    pub(super) fn arguments_owner(&self) -> usize {
        let mut owner = self.idx;
        while self.m.fns[owner].captures_arguments() {
            owner = self.m.fns[owner].parent;
        }
        self.function_id(owner)
    }

    pub(super) fn read_arguments(&mut self, span: Span) -> Result<String> {
        let Some(slot) = &self.arguments else {
            if !self.m.commonjs_goal {
                self.throw_error("ReferenceError", "arguments is not defined");
                return Ok(self.undefined());
            }
            return unsupported(span, "top-level CommonJS `arguments`");
        };
        let value = self.op(format!("dyn.load {slot}"));
        self.flow.connect(
            Flow::Arguments(self.arguments_owner()),
            self.value_flow(&value),
        );
        Ok(value)
    }

    pub(super) fn write_arguments(&mut self, span: Span, value: &str) -> Result<()> {
        let Some(slot) = &self.arguments else {
            return unsupported(span, "assignment to an unmodeled `arguments` binding");
        };
        self.line(format!("dyn.store {value}, {slot}"));
        self.flow.connect(
            self.value_flow(value),
            Flow::Arguments(self.arguments_owner()),
        );
        Ok(())
    }
}
