// Counted loops whose fast bodies consist solely of native Float64 accesses
// and arithmetic. The compiled generic loop handles a failed layout proof.
use super::*;

#[derive(Clone, Copy)]
enum Kernel<'e, 'a> {
    Sum(&'e IdentifierReference<'a>),
    StoreIndex,
    StoreConstant(f64),
}

struct CountedLoop<'e, 'a> {
    receiver: &'e IdentifierReference<'a>,
    count: u64,
    kernel: Kernel<'e, 'a>,
}

fn identifier<'e, 'a>(expression: &'e Expression<'a>) -> Option<&'e IdentifierReference<'a>> {
    match unwrap(expression) {
        Expression::Identifier(id) => Some(id),
        _ => None,
    }
}

impl FnGen<'_, '_, '_> {
    fn counted_binary_loop<'e, 'a>(
        &self,
        node: &'e ForStatement<'a>,
    ) -> Option<CountedLoop<'e, 'a>> {
        let Some(ForStatementInit::VariableDeclaration(init)) = &node.init else {
            return None;
        };
        let [declaration] = init.declarations.as_slice() else {
            return None;
        };
        let induction = declaration.id.get_binding_identifier()?.symbol_id.get()?;
        if init.kind != VariableDeclarationKind::Let
            || self.m.closures.cells.contains(&induction)
            || !matches!(unwrap(declaration.init.as_ref()?), Expression::NumericLiteral(n) if n.value == 0.0)
        {
            return None;
        }
        let Expression::BinaryExpression(test) = unwrap(node.test.as_ref()?) else {
            return None;
        };
        let Expression::NumericLiteral(limit) = unwrap(&test.right) else {
            return None;
        };
        let Expression::UpdateExpression(update) = unwrap(node.update.as_ref()?) else {
            return None;
        };
        let SimpleAssignmentTarget::AssignmentTargetIdentifier(counter) = &update.argument else {
            return None;
        };
        let bound = limit.value;
        if test.operator != BinaryOperator::LessThan
            || self.symbol(identifier(&test.left)?)? != induction
            || !(bound > 0.0 && bound <= 9007199254740991.0 && bound.fract() == 0.0)
            || update.operator != UpdateOperator::Increment
            || self.symbol(counter)? != induction
        {
            return None;
        }

        let statement = match &node.body {
            Statement::BlockStatement(block) => match block.body.as_slice() {
                [statement] => statement,
                _ => return None,
            },
            statement => statement,
        };
        let Statement::ExpressionStatement(statement) = statement else {
            return None;
        };
        let Expression::AssignmentExpression(assignment) = unwrap(&statement.expression) else {
            return None;
        };
        let (member, kernel) = match (&assignment.left, assignment.operator) {
            (AssignmentTarget::AssignmentTargetIdentifier(sum), AssignmentOperator::Addition) => {
                let symbol = self.symbol(sum)?;
                if !matches!(self.m.bindings.get(&symbol), Some(Binding::Local { owner, konst: false, .. }) if *owner == self.idx)
                    || symbol == induction
                    || self.m.closures.cells.contains(&symbol)
                {
                    return None;
                }
                let Expression::ComputedMemberExpression(member) = unwrap(&assignment.right) else {
                    return None;
                };
                (member.as_ref(), Kernel::Sum(sum))
            }
            (AssignmentTarget::ComputedMemberExpression(member), AssignmentOperator::Assign) => {
                let kernel = match unwrap(&assignment.right) {
                    Expression::NumericLiteral(value) => Kernel::StoreConstant(value.value),
                    Expression::Identifier(id) if self.symbol(id)? == induction => {
                        Kernel::StoreIndex
                    }
                    _ => return None,
                };
                (member.as_ref(), kernel)
            }
            _ => return None,
        };
        let receiver = identifier(&member.object)?;
        let receiver_symbol = self.symbol(receiver)?;
        if member.optional
            || self.symbol(identifier(&member.expression)?)? != induction
            || receiver_symbol == induction
            || !matches!(self.m.bindings.get(&receiver_symbol), Some(Binding::Local { owner, .. }) if *owner == self.idx)
        {
            return None;
        }
        Some(CountedLoop {
            receiver,
            count: bound as u64,
            kernel,
        })
    }

    pub(super) fn binary_loop_guard(&mut self, node: &ForStatement<'_>) -> Result<Option<String>> {
        let Some(counted) = self.counted_binary_loop(node) else {
            return Ok(None);
        };
        // Compound assignment reads its accumulator before evaluating a[i].
        let initial = match counted.kernel {
            Kernel::Sum(accumulator) => self.read_ident(accumulator)?,
            _ => self.number(0.0),
        };
        let receiver = self.read_ident(counted.receiver)?;
        let span = self.val();
        self.line(format!(
            "{span}:2 = {dyn_op_binary_float64_span} {receiver}, {initial}, {}",
            counted.count,
            dyn_op_binary_float64_span = crate::dyn_ops::DynOp::BinaryFloat64Span
        ));
        let fast = self.block();
        let generic = self.block();
        let join = self.block();
        self.term(format!("cf.cond_br {span}#1, {fast}, {generic}"));
        self.start(&fast);
        let zero = self.op("arith.constant 0 : i64".into());
        let one = self.op("arith.constant 1 : i64".into());
        let limit = self.op(format!("arith.constant {} : i64", counted.count));
        let test = self.block();
        let body = self.block();
        let done = self.block();
        let index = self.val();
        let result = self.val();
        let is_sum = matches!(counted.kernel, Kernel::Sum(_));
        if is_sum {
            let initial = self.op(format!(
                "{dyn_op_number_unbox} {initial}",
                dyn_op_number_unbox = crate::dyn_ops::DynOp::NumberUnbox
            ));
            self.term(format!("cf.br {test}({zero}, {initial} : i64, f64)"));
            self.start(&format!("{test}({index}: i64, {result}: f64)"));
        } else {
            self.term(format!("cf.br {test}({zero} : i64)"));
            self.start(&format!("{test}({index}: i64)"));
        }
        let under_limit = self.op(format!("arith.cmpi ult, {index}, {limit} : i64"));
        self.term(format!("cf.cond_br {under_limit}, {body}, {done}"));
        self.start(&body);
        let next = self.op(format!("arith.addi {index}, {one} : i64"));
        match counted.kernel {
            Kernel::Sum(_) => {
                let value = self.op(format!(
                    "{dyn_op_binary_float64_load} {span}#0, {index}",
                    dyn_op_binary_float64_load = crate::dyn_ops::DynOp::BinaryFloat64Load
                ));
                let sum = self.op(format!("arith.addf {result}, {value} : f64"));
                self.term(format!("cf.br {test}({next}, {sum} : i64, f64)"));
            }
            store => {
                let value = match store {
                    Kernel::StoreConstant(n) => {
                        self.op(format!("arith.constant 0x{:016X} : f64", n.to_bits()))
                    }
                    _ => self.op(format!("arith.uitofp {index} : i64 to f64")),
                };
                self.line(format!(
                    "{dyn_op_binary_float64_store} {span}#0, {index}, {value}",
                    dyn_op_binary_float64_store = crate::dyn_ops::DynOp::BinaryFloat64Store
                ));
                self.term(format!("cf.br {test}({next} : i64)"));
            }
        }
        self.start(&done);
        if let Kernel::Sum(accumulator) = counted.kernel {
            let boxed = self.op(format!(
                "{dyn_op_number_box} {result}",
                dyn_op_number_box = crate::dyn_ops::DynOp::NumberBox
            ));
            self.flow.seed(self.value_flow(&boxed), Fact::Primitive);
            self.store_binding(self.symbol(accumulator).expect("checked local"), &boxed);
        }
        self.jump(&join);
        self.start(&generic);
        Ok(Some(join))
    }
}
