// Fuse a private counted producer with a consumer that only accumulates
// numbers. There is no reentry or abrupt close on the guarded path.
use super::*;

struct NumericFold<'e, 'a> {
    call: &'e CallExpression<'a>,
    accumulator: SymbolId,
    initial_index: f64,
    predicate: &'static str,
}

fn without_block<'e, 'a>(statement: &'e Statement<'a>) -> &'e Statement<'a> {
    match statement {
        Statement::BlockStatement(block) if block.body.len() == 1 => &block.body[0],
        _ => statement,
    }
}

fn identifier<'e, 'a>(expression: &'e Expression<'a>) -> Option<&'e IdentifierReference<'a>> {
    match unwrap(expression) {
        Expression::Identifier(id) => Some(id),
        _ => None,
    }
}

impl FnGen<'_, '_, '_> {
    fn fold_candidate<'e, 'a>(&self, node: &'e ForOfStatement<'a>) -> Option<NumericFold<'e, 'a>> {
        let Expression::CallExpression(call) = unwrap(&node.right) else {
            return None;
        };
        if call.optional || call.arguments.len() != 1 || has_spread(&call.arguments) {
            return None;
        }

        let declaration = self.symbol(identifier(&call.callee)?)?;
        let &target = self.m.closures.declarations.get(&declaration)?;
        let function = &self.m.fns[target];
        if function.parent != self.idx
            || function.block_declaration
            || self.m.closures.var_initializers.contains(&declaration)
            || self.m.scoping.symbol_is_mutated(declaration)
        {
            return None;
        }

        let FunctionNode::Ordinary(producer) = function.node else {
            return None;
        };
        if !producer.generator
            || producer.r#async
            || !patterns::simple_parameters(&producer.params)
            || producer.params.items.len() != 1
        {
            return None;
        }
        let limit = producer.params.items[0]
            .pattern
            .get_binding_identifier()?
            .symbol_id
            .get()?;
        let [Statement::ForStatement(counted)] = producer.body.as_ref()?.statements.as_slice()
        else {
            return None;
        };
        let Some(ForStatementInit::VariableDeclaration(initializer)) = &counted.init else {
            return None;
        };
        if initializer.kind != VariableDeclarationKind::Let || initializer.declarations.len() != 1 {
            return None;
        }
        let induction = &initializer.declarations[0];
        let index = induction.id.get_binding_identifier()?.symbol_id.get()?;
        let Expression::NumericLiteral(initial_index) = unwrap(induction.init.as_ref()?) else {
            return None;
        };
        let Expression::BinaryExpression(test) = unwrap(counted.test.as_ref()?) else {
            return None;
        };
        let predicate = match test.operator {
            BinaryOperator::LessThan => "olt",
            BinaryOperator::LessEqualThan => "ole",
            _ => return None,
        };
        let Expression::UpdateExpression(update) = unwrap(counted.update.as_ref()?) else {
            return None;
        };
        let SimpleAssignmentTarget::AssignmentTargetIdentifier(update_id) = &update.argument else {
            return None;
        };
        let Statement::ExpressionStatement(yield_statement) = without_block(&counted.body) else {
            return None;
        };
        let Expression::YieldExpression(yielded) = unwrap(&yield_statement.expression) else {
            return None;
        };
        if self.symbol(identifier(&test.left)?)? != index
            || self.symbol(identifier(&test.right)?)? != limit
            || update.operator != UpdateOperator::Increment
            || self.symbol(update_id)? != index
            || yielded.delegate
            || self.symbol(identifier(yielded.argument.as_ref()?)?)? != index
        {
            return None;
        }

        let ForStatementLeft::VariableDeclaration(binding) = &node.left else {
            return None;
        };
        if !binding.kind.is_lexical() {
            return None;
        }
        let item = binding.declarations[0]
            .id
            .get_binding_identifier()?
            .symbol_id
            .get()?;
        let Statement::ExpressionStatement(consume) = without_block(&node.body) else {
            return None;
        };
        let Expression::AssignmentExpression(add) = unwrap(&consume.expression) else {
            return None;
        };
        let AssignmentTarget::AssignmentTargetIdentifier(accumulator) = &add.left else {
            return None;
        };
        let accumulator = self.symbol(accumulator)?;
        if add.operator != AssignmentOperator::Addition
            || self.symbol(identifier(&add.right)?)? != item
            || !matches!(self.m.bindings.get(&accumulator), Some(Binding::Local { owner, konst: false, .. }) if *owner == self.idx)
            || self.m.closures.cells.contains(&accumulator)
        {
            return None;
        }

        Some(NumericFold {
            call,
            accumulator,
            initial_index: initial_index.value,
            predicate,
        })
    }

    pub(super) fn fuse_for_of(
        &mut self,
        node: &ForOfStatement<'_>,
        exit: &str,
    ) -> Result<Option<String>> {
        let Some(fold) = self.fold_candidate(node) else {
            return Ok(None);
        };
        let callee = self.expr(&fold.call.callee)?;
        let limit = self.expr(fold.call.arguments[0].to_expression())?;
        let initial = self.load_binding(fold.accumulator);
        let guard = self.op(format!(
            "{dyn_op_generator_fold_guard} {callee}, {initial}, {limit}",
            dyn_op_generator_fold_guard = crate::dyn_ops::DynOp::GeneratorFoldGuard
        ));
        let fast = self.block();
        let generic = self.block();
        let test = self.block();
        let body = self.block();
        let finish = self.block();
        let guard = self.truthy(&guard);
        self.term(format!("cf.cond_br {guard}, {fast}, {generic}"));

        self.start(&fast);
        let bound = self.op(format!(
            "{dyn_op_number_unbox} {limit}",
            dyn_op_number_unbox = crate::dyn_ops::DynOp::NumberUnbox
        ));
        let initial = self.op(format!(
            "{dyn_op_number_unbox} {initial}",
            dyn_op_number_unbox = crate::dyn_ops::DynOp::NumberUnbox
        ));
        let counter = self.op(format!(
            "arith.constant 0x{:016X} : f64",
            fold.initial_index.to_bits()
        ));
        let one = self.op("arith.constant 1.0 : f64".into());
        self.term(format!("cf.br {test}({counter}, {initial} : f64, f64)"));
        let counter = self.val();
        let sum = self.val();
        self.start(&format!("{test}({counter}: f64, {sum}: f64)"));
        let under_limit = self.op(format!(
            "arith.cmpf {}, {counter}, {bound} : f64",
            fold.predicate
        ));
        self.term(format!("cf.cond_br {under_limit}, {body}, {finish}"));
        self.start(&body);
        let total = self.op(format!("arith.addf {sum}, {counter} : f64"));
        let increment = self.op(format!("arith.addf {counter}, {one} : f64"));
        self.term(format!("cf.br {test}({increment}, {total} : f64, f64)"));
        self.start(&finish);
        let result = self.op(format!(
            "{dyn_op_number_box} {sum}",
            dyn_op_number_box = crate::dyn_ops::DynOp::NumberBox
        ));
        self.flow.seed(self.value_flow(&result), Fact::Primitive);
        self.store_binding(fold.accumulator, &result);
        self.jump(exit);

        self.start(&generic);
        let receiver = self.undefined();
        let label = self.callee_label(&fold.call.callee);
        let iterator = self.op(format!(
            "{dyn_op_invoke} {callee}, {receiver}({limit}) {label}",
            dyn_op_invoke = crate::dyn_ops::DynOp::Invoke
        ));
        self.check_call(&iterator, None, &callee, Some(&[limit]), fold.call.span);
        Ok(Some(iterator))
    }
}
