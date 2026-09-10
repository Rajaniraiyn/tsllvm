//! Const-evaluable TypeScript enums (numeric only).
//!
//! `enum E { A, B = 3, C = A + B }` registers `E.A → 0.0` etc. in
//! `Gen::enum_consts` — the classic const-enum inlining (Zero-cost:
//! no object is ever allocated). String enums need string values
//! (planned); member access is `E.A` (identifier form).

use std::collections::HashMap;

use anyhow::{anyhow, Result};
use oxc_ast::ast::{Expression, Statement, TSEnumDeclaration, TSEnumMemberName};

use super::Gen;

/// Collect one enum's members → `Enum.Member` constants.
pub(crate) fn collect_enum(
    gen: &mut Gen<'_>,
    decl: &TSEnumDeclaration<'_>,
) -> Result<()> {
    let ename = decl.id.name.as_str().to_string();
    gen.claim(&ename)?;
    let mut table: HashMap<String, f64> = HashMap::new();
    let mut next = 0.0;
    for m in decl.body.members.iter() {
        let mname = match &m.id {
            TSEnumMemberName::Identifier(id) => id.name.as_str().to_string(),
            TSEnumMemberName::String(s) => s.value.as_str().to_string(),
            _ => anyhow::bail!("computed enum member names unsupported in V0"),
        };
        let v = match &m.initializer {
            None => next,
            Some(e) => const_eval(e, &table).ok_or_else(|| {
                anyhow!("enum member `{ename}.{mname}` needs a constant initializer in V0")
            })?,
        };
        next = v + 1.0;
        table.insert(mname.clone(), v);
        gen.enum_consts.insert(format!("{ename}.{mname}"), v);
    }
    gen.enums.insert(ename.clone());
    gen.prune_notes
        .push(format!("inlined enum {ename} ({} members)", table.len()));
    Ok(())
}

/// Constant expressions over literals + earlier members.
fn const_eval(e: &Expression<'_>, table: &HashMap<String, f64>) -> Option<f64> {
    match e {
        Expression::NumericLiteral(n) => Some(n.value),
        Expression::BooleanLiteral(b) => Some(f64::from(u8::from(b.value))),
        Expression::ParenthesizedExpression(p) => const_eval(&p.expression, table),
        Expression::Identifier(id) => table.get(id.name.as_str()).copied(),
        Expression::UnaryExpression(ue) => {
            let v = const_eval(&ue.argument, table)?;
            match ue.operator {
                oxc_syntax::operator::UnaryOperator::UnaryNegation => Some(-v),
                oxc_syntax::operator::UnaryOperator::UnaryPlus => Some(v),
                _ => None,
            }
        }
        Expression::BinaryExpression(be) => {
            let l = const_eval(&be.left, table)?;
            let r = const_eval(&be.right, table)?;
            eval_binary(l, be.operator, r)
        }
        _ => None,
    }
}

/// Numeric binary evaluation (shared const-eval core).
fn eval_binary(l: f64, op: oxc_syntax::operator::BinaryOperator, r: f64) -> Option<f64> {
    use oxc_syntax::operator::BinaryOperator as Op;
    match op {
        Op::Addition => Some(l + r),
        Op::Subtraction => Some(l - r),
        Op::Multiplication => Some(l * r),
        Op::Division => Some(l / r),
        Op::Remainder => Some(l % r),
        Op::Exponential => Some(l.powf(r)),
        _ => None,
    }
}

/// Handle `enum` / `export enum` statements in pass 0 (else erased).
pub(crate) fn collect_stmt(gen: &mut Gen<'_>, stmt: &Statement<'_>) -> Result<()> {
    match stmt {
        Statement::TSEnumDeclaration(d) => collect_enum(gen, d),
        Statement::ExportDeclaration(e) => match &e.declaration {
            super::Declaration::TSEnumDeclaration(d) => collect_enum(gen, d),
            _ => Ok(()),
        },
        _ => Ok(()),
    }
}
