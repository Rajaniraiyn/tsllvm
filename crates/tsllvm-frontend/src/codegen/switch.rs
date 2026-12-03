use super::*;
use std::collections::BTreeMap;

fn int32_case(expression: &Expression<'_>) -> Option<i32> {
    let number = match unwrap(expression) {
        Expression::NumericLiteral(literal) => literal.value,
        Expression::UnaryExpression(unary) if unary.operator == UnaryOperator::UnaryNegation => {
            let Expression::NumericLiteral(literal) = unwrap(&unary.argument) else {
                return None;
            };
            -literal.value
        }
        _ => return None,
    };
    let integer = number as i32;
    (f64::from(integer) == number).then_some(integer)
}

impl FnGen<'_, '_, '_> {
    fn int32_switch_dispatch(
        &mut self,
        statement: &SwitchStatement<'_>,
        discriminant: &str,
        bodies: &[String],
        fallback: &str,
    ) -> bool {
        if std::env::var_os("TSLLVM_DISABLE_INT32_SWITCH").is_some() {
            return false;
        }
        let mut targets = BTreeMap::new();
        for (case, body) in statement.cases.iter().zip(bodies) {
            let Some(test) = &case.test else { continue };
            let Some(key) = int32_case(test) else {
                return false;
            };
            // Strict equality selects the first duplicate, including ±0.
            targets.entry(key).or_insert(body);
        }
        if targets.len() < 4 {
            return false;
        }

        let numeric = self.block();
        let dispatch = self.block();
        let is_number = self.op(format!(
            "{dyn_op_number_pair} {discriminant}, {discriminant}",
            dyn_op_number_pair = crate::dyn_ops::DynOp::NumberPair
        ));
        self.term(format!("cf.cond_br {is_number}, {numeric}, {fallback}"));
        self.start(&numeric);
        let number = self.op(format!(
            "{dyn_op_unbox_scalar} {discriminant} : f64",
            dyn_op_unbox_scalar = crate::dyn_ops::DynOp::UnboxScalar
        ));
        let word = self.op(format!(
            "{dyn_op_number_to_int32} {number}",
            dyn_op_number_to_int32 = crate::dyn_ops::DynOp::NumberToInt32
        ));
        let roundtrip = self.op(format!("arith.sitofp {word} : i32 to f64"));
        // ToInt32 can truncate or wrap. Only an exact round trip can match.
        let exact = self.op(format!("arith.cmpf oeq, {number}, {roundtrip} : f64"));
        self.term(format!("cf.cond_br {exact}, {dispatch}, {fallback}"));
        self.start(&dispatch);
        let mut switch = format!("cf.switch {word} : i32, [default: {fallback}");
        for (key, body) in targets {
            let _ = write!(switch, ", {key}: {body}");
        }
        switch.push(']');
        self.term(switch);
        true
    }

    pub(super) fn switch_stmt(
        &mut self,
        statement: &SwitchStatement<'_>,
        labels: Vec<String>,
    ) -> Result<()> {
        let discriminant = self.expr(&statement.discriminant)?;
        for case in &statement.cases {
            self.enter_lexicals(&case.consequent);
        }
        for case in &statement.cases {
            self.hoist_functions(&case.consequent);
        }

        let exit = self.block();
        let bodies: Vec<_> = statement.cases.iter().map(|_| self.block()).collect();
        let fallback = statement
            .cases
            .iter()
            .position(|case| case.test.is_none())
            .map_or(&exit, |index| &bodies[index]);
        if !self.int32_switch_dispatch(statement, &discriminant, &bodies, fallback) {
            // Search non-default clauses in source order until one matches.
            for (case, body) in statement.cases.iter().zip(&bodies) {
                let Some(test) = &case.test else { continue };
                let candidate = self.expr(test)?;
                let equal = self.binary(BinOp::StrictEquality, &discriminant, &candidate);
                let matched = self.truthy(&equal);
                let next = self.block();
                self.term(format!("cf.cond_br {matched}, {body}, {next}"));
                self.start(&next);
            }
            self.jump(fallback);
        }

        self.targets.push(LoopTarget {
            labels,
            brk: exit.clone(),
            cont: None,
            unlabeled_break: true,
            finally_depth: self.finalizers.len(),
            close_on_break: false,
        });
        for (case, body) in statement.cases.iter().zip(&bodies) {
            self.start(body);
            self.emit_stmts(&case.consequent)?;
        }
        self.targets.pop();
        self.start(&exit);
        Ok(())
    }
}
