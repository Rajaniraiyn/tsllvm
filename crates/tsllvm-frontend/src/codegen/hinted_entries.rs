//! A bounded native version for pure Number expression bodies.
use super::*;
use crate::hints::Hint;

enum NumberExpr {
    Parameter(usize),
    Constant(f64),
    Binary(&'static str, Box<Self>, Box<Self>),
}

impl NumberExpr {
    fn plan(
        expr: &Expression<'_>,
        module: &Module<'_, '_>,
        params: &[(SymbolId, Span)],
        arithmetic: &mut usize,
    ) -> Option<Self> {
        Some(match unwrap(expr) {
            Expression::Identifier(id) => {
                let symbol = module.symbol(id)?;
                Self::Parameter(params.iter().rposition(|&(param, _)| param == symbol)?)
            }
            Expression::NumericLiteral(literal) => Self::Constant(literal.value),
            Expression::BinaryExpression(binary) => {
                let op = match binary.operator {
                    BinaryOperator::Addition => "addf",
                    BinaryOperator::Subtraction => "subf",
                    BinaryOperator::Multiplication => "mulf",
                    BinaryOperator::Division => "divf",
                    _ => return None,
                };
                *arithmetic += 1;
                if *arithmetic > 8 {
                    return None;
                }
                let lhs = Self::plan(&binary.left, module, params, arithmetic)?;
                let rhs = Self::plan(&binary.right, module, params, arithmetic)?;
                Self::Binary(op, Box::new(lhs), Box::new(rhs))
            }
            _ => return None,
        })
    }

    fn emit(&self, output: &mut String, next: &mut usize) -> String {
        let op = match self {
            Self::Parameter(index) => return format!("%p{index}"),
            Self::Constant(value) => format!("arith.constant 0x{:016X} : f64", value.to_bits()),
            Self::Binary(op, lhs, rhs) => {
                let lhs = lhs.emit(output, next);
                let rhs = rhs.emit(output, next);
                format!("arith.{op} {lhs}, {rhs} : f64")
            }
        };
        let value = format!("%n{next}");
        *next += 1;
        let _ = writeln!(output, "    {value} = {op}");
        value
    }
}

fn returned_expression<'a>(body: &'a FunctionBody<'a>) -> Option<&'a Expression<'a>> {
    if let [Statement::ReturnStatement(stmt)] = body.statements.as_slice() {
        stmt.argument.as_ref()
    } else {
        None
    }
}

impl FnGen<'_, '_, '_> {
    /// Keep the public JS calling convention and put the representation guard
    /// before the original body. Its miss edge still runs ordinary JS.
    pub(super) fn emit_hinted_number_entry(
        &mut self,
        params: &[(SymbolId, Span)],
    ) -> Option<String> {
        let info = &self.m.fns[self.idx];
        if !(1..=4).contains(&params.len())
            || info.is_async()
            || info.is_generator()
            || info.method_source.is_some()
            || info.takes_argument_vector(self.m.scoping)
            || !self
                .m
                .hints
                .get(info.node.span())
                .is_some_and(Hint::is_numeric)
            || params
                .iter()
                .any(|&(_, span)| !self.m.hints.get(span).is_some_and(Hint::is_numeric))
        {
            return None;
        }
        let expr = match info.node {
            FunctionNode::Ordinary(f) => returned_expression(f.body.as_ref()?)?,
            FunctionNode::Arrow(f) => match &f.body {
                ArrowFunctionBody::FunctionBody(body) => returned_expression(body)?,
                body => body.to_expression(),
            },
            _ => return None,
        };
        let mut arithmetic = 0;
        let expression = NumberExpr::plan(expr, self.m, params, &mut arithmetic)?;
        if arithmetic < 2 {
            return None;
        }

        let name = format!("{}.number", info.symbol);
        let generic = self.block();
        for index in (0..params.len()).step_by(2) {
            let other = (index + 1).min(params.len() - 1);
            let numbers = self.op(format!(
                "{dyn_op_number_pair} %arg{index}, %arg{other}",
                dyn_op_number_pair = crate::dyn_ops::DynOp::NumberPair
            ));
            let hit = self.block();
            self.term(format!("cf.cond_br {numbers}, {hit}, {generic}"));
            self.start(&hit);
        }

        let args = (0..params.len())
            .map(|index| {
                self.op(format!(
                    "{dyn_op_unbox_scalar} %arg{index} : f64",
                    dyn_op_unbox_scalar = crate::dyn_ops::DynOp::UnboxScalar
                ))
            })
            .collect::<Vec<_>>()
            .join(", ");
        let types = vec!["f64"; params.len()].join(", ");
        let number = self.op(format!("func.call @{name}({args}) : ({types}) -> f64"));
        let value = self.bounded(
            format!(
                "{dyn_op_box_scalar} {number} : f64",
                dyn_op_box_scalar = crate::dyn_ops::DynOp::BoxScalar
            ),
            40,
        );
        self.complete(Completion::Return, Some(&value));
        self.start(&generic);

        let signature = (0..params.len())
            .map(|index| format!("%p{index}: f64"))
            .collect::<Vec<_>>()
            .join(", ");
        let mut output = String::new();
        let function = FunctionBuilder::new(&name)
            .arguments(&signature)
            .returns(Some("f64"))
            .private(true);
        function.begin(&mut output);
        let result = expression.emit(&mut output, &mut 0);
        function.return_value(&mut output, &result);
        FunctionBuilder::end(&mut output, None);
        Some(output)
    }
}
