//! A closed entry with one finite private continuation can use native branches.
use super::*;

/// The entire entry must consist of constant console writes and one ignored
/// async arrow call. The only intervening jobs would have been scalar awaits.
/// In particular no call in this region can publish a tick or observe a
/// Promise, timer, or the realm.
struct PrivateEntry<'a, 'p> {
    before: &'p [Statement<'a>],
    after: &'p [Statement<'a>],
    body: &'p [Statement<'a>],
    first_await: usize,
}

impl<'a, 'p> PrivateEntry<'a, 'p> {
    fn recognize(program: &'p Program<'a>) -> Option<Self> {
        let statements = program.body.as_slice();
        let index = statements.iter().position(|stmt| !constant_log(stmt))?;
        let Expression::CallExpression(call) = statement_expression(&statements[index])? else {
            return None;
        };
        let Expression::ArrowFunctionExpression(arrow) = unwrap(&call.callee) else {
            return None;
        };
        if !arrow.r#async
            || call.optional
            || !call.arguments.is_empty()
            || !arrow.params.items.is_empty()
            || arrow.params.rest.is_some()
        {
            return None;
        }
        let ArrowFunctionBody::FunctionBody(body) = &arrow.body else {
            return None;
        };
        let after = &statements[index + 1..];
        if !after.iter().all(constant_log)
            || !body
                .statements
                .iter()
                .all(|s| constant_log(s) || scalar_await(s))
        {
            return None;
        }
        let first_await = body.statements.iter().position(scalar_await)?;
        Some(Self {
            before: &statements[..index],
            after,
            body: &body.statements,
            first_await,
        })
    }
}

fn statement_expression<'s, 'a>(statement: &'s Statement<'a>) -> Option<&'s Expression<'a>> {
    match statement {
        Statement::ExpressionStatement(stmt) => Some(unwrap(&stmt.expression)),
        _ => None,
    }
}

fn constant_log(statement: &Statement<'_>) -> bool {
    let Some(Expression::CallExpression(call)) = statement_expression(statement) else {
        return false;
    };
    let Expression::StaticMemberExpression(member) = unwrap(&call.callee) else {
        return false;
    };
    !call.optional
        && !member.optional
        && member.property.name == "log"
        && matches!(unwrap(&member.object), Expression::Identifier(id) if id.name == "console")
        && call.arguments.iter().all(|arg| {
            !matches!(arg, Argument::SpreadElement(_))
                && async_functions::scalar_literal(arg.to_expression())
        })
}

fn scalar_await(statement: &Statement<'_>) -> bool {
    matches!(statement_expression(statement), Some(Expression::AwaitExpression(node))
        if async_functions::scalar_literal(&node.argument))
}

impl Module<'_, '_> {
    pub(super) fn emit_private_async_entry(
        &self,
        program: &Program<'_>,
        flow: &mut ErrorFlow,
    ) -> Result<Option<String>> {
        let Some(entry) = PrivateEntry::recognize(program) else {
            return Ok(None);
        };
        let mut g = FnGen::new(self, 0, flow);
        g.stmts(entry.before)?;
        g.stmts(&entry.body[..entry.first_await])?;
        g.stmts(entry.after)?;
        for statement in &entry.body[entry.first_await..] {
            if !scalar_await(statement) {
                g.stmt(statement)?;
            }
        }
        g.term("return".into());
        g.emit_exception_exit();
        let mut output = String::new();
        FunctionBuilder::new("tsjs_main").begin(&mut output);
        output.push_str(&g.body);
        FunctionBuilder::end(&mut output, Some(g.location()));
        Ok(Some(output))
    }
}
