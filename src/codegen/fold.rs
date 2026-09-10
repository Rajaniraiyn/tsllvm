use super::*;
// ---------------------------------------------------------------------------
// AST helpers (LLVM-free, unit-testable)
// ---------------------------------------------------------------------------

pub(crate) fn function_name(f: &Function<'_>) -> Result<String> {
    f.id.as_ref()
        .map_or_else(
            || anyhow::bail!("anonymous functions not supported in V0"),
            |id| Ok(id.name.as_str().to_string()),
        )
}

pub(crate) fn binding_name(pat: &BindingPattern<'_>) -> String {
    match pat {
        BindingPattern::BindingIdentifier(id) => id.name.as_str().to_string(),
        BindingPattern::AssignmentPattern(p) => binding_name(&p.left),
        _ => "<destructuring-unsupported>".to_string(),
    }
}

/// Type-only / module-structure statements erased before codegen (pruning).
pub(crate) fn is_erasable(s: &Statement<'_>) -> bool {
    matches!(
        s,
        Statement::TSTypeAliasDeclaration(_)
            | Statement::TSInterfaceDeclaration(_)
            | Statement::TSEnumDeclaration(_)
            | Statement::TSExternalModuleDeclaration(_)
            | Statement::TSNamespaceDeclaration(_)
            | Statement::TSGlobalDeclaration(_)
            | Statement::TSImportEqualsDeclaration(_)
            | Statement::ImportDeclaration(_)
            | Statement::ExportAllDeclaration(_)
            | Statement::ExportDefaultDeclaration(_)
            | Statement::ExportNamedDeclaration(_)
            | Statement::ExportFromDeclaration(_)
            | Statement::TSExportAssignment(_)
            | Statement::TSNamespaceExportDeclaration(_)
            | Statement::DebuggerStatement(_)
            | Statement::EmptyStatement(_)
    )
}

pub(crate) fn argument_to_expression<'a, 'b>(arg: &'a Argument<'b>) -> Result<&'a Expression<'b>> {
    arg.as_expression()
        .ok_or_else(|| anyhow!("spread args not supported in V0"))
}

/// Zig-`comptime` lesson: evaluate pure constant expressions during
/// lowering so LLVM never sees them. Handles nesting (`(2+3)*4`), unary
/// (`-x`, `!x`), and logical ops over constants.
pub(crate) fn fold_const(e: &Expression<'_>) -> Option<f64> {
    match e {
        Expression::NumericLiteral(n) => Some(n.value),
        Expression::BooleanLiteral(b) => Some(f64::from(u8::from(b.value))),
        Expression::NullLiteral(_) => Some(0.0),
        Expression::ParenthesizedExpression(p) => fold_const(&p.expression),
        Expression::BinaryExpression(be) => fold_binary(&be.left, be.operator, &be.right),
        Expression::UnaryExpression(ue) => {
            let v = fold_const(&ue.argument)?;
            match ue.operator {
                UnaryOperator::UnaryNegation => Some(-v),
                UnaryOperator::UnaryPlus => Some(v),
                UnaryOperator::LogicalNot => Some(f64::from(u8::from(v == 0.0))),
                _ => None,
            }
        }
        Expression::LogicalExpression(le) => {
            let l = fold_const(&le.left)?;
            match le.operator {
                LogicalOperator::And => {
                    if l == 0.0 {
                        Some(0.0)
                    } else {
                        Some(f64::from(u8::from(fold_const(&le.right)? != 0.0)))
                    }
                }
                LogicalOperator::Or | LogicalOperator::Coalesce => {
                    if l != 0.0 {
                        Some(1.0)
                    } else {
                        Some(fold_const(&le.right)?)
                    }
                }
            }
        }
        _ => None,
    }
}

/// OXC-side constant folding for pure numeric binary ops.
pub(crate) fn fold_binary(l: &Expression<'_>, op: BinaryOperator, r: &Expression<'_>) -> Option<f64> {
    let lv = fold_const(l)?;
    let rv = fold_const(r)?;
    match op {
        BinaryOperator::Addition => Some(lv + rv),
        BinaryOperator::Subtraction => Some(lv - rv),
        BinaryOperator::Multiplication => Some(lv * rv),
        BinaryOperator::Division => Some(lv / rv),
        BinaryOperator::Remainder => Some(lv % rv),
        BinaryOperator::Exponential => Some(lv.powf(rv)),
        BinaryOperator::LessThan => Some(f64::from(u8::from(lv < rv))),
        BinaryOperator::LessEqualThan => Some(f64::from(u8::from(lv <= rv))),
        BinaryOperator::GreaterThan => Some(f64::from(u8::from(lv > rv))),
        BinaryOperator::GreaterEqualThan => Some(f64::from(u8::from(lv >= rv))),
        BinaryOperator::Equality | BinaryOperator::StrictEquality => {
            Some(f64::from(u8::from(lv == rv)))
        }
        BinaryOperator::Inequality | BinaryOperator::StrictInequality => {
            Some(f64::from(u8::from(lv != rv)))
        }
        _ => None,
    }
}

/// Shallow literal read (used for type-inference hints, not folding).
pub(crate) fn as_number(e: &Expression<'_>) -> Option<f64> {
    match e {
        Expression::NumericLiteral(n) => Some(n.value),
        Expression::BooleanLiteral(b) => Some(f64::from(u8::from(b.value))),
        Expression::ParenthesizedExpression(p) => as_number(&p.expression),
        _ => None,
    }
}

/// Collect direct `f(...)` callee names (for reachability pruning).
pub(crate) fn collect_calls_expr(e: &Expression<'_>, out: &mut HashSet<String>) {
    match e {
        Expression::CallExpression(ce) => {
            if let Expression::Identifier(id) = &ce.callee {
                out.insert(id.name.as_str().to_string());
            }
            for a in ce.arguments.iter() {
                if let Some(ae) = a.as_expression() {
                    collect_calls_expr(ae, out);
                }
            }
            if let Expression::StaticMemberExpression(_) = &ce.callee {
                // console.* — not a user function.
            }
        }
        Expression::BinaryExpression(be) => {
            collect_calls_expr(&be.left, out);
            collect_calls_expr(&be.right, out);
        }
        Expression::LogicalExpression(le) => {
            collect_calls_expr(&le.left, out);
            collect_calls_expr(&le.right, out);
        }
        Expression::UnaryExpression(ue) => collect_calls_expr(&ue.argument, out),
        Expression::ConditionalExpression(ce) => {
            collect_calls_expr(&ce.test, out);
            collect_calls_expr(&ce.consequent, out);
            collect_calls_expr(&ce.alternate, out);
        }
        Expression::AssignmentExpression(ae) => collect_calls_expr(&ae.right, out),
        Expression::ArrayExpression(arr) => {
            for el in arr.elements.iter() {
                if let Some(e) = el.as_expression() {
                    collect_calls_expr(e, out);
                }
            }
        }
        Expression::ComputedMemberExpression(cm) => {
            collect_calls_expr(&cm.object, out);
            collect_calls_expr(&cm.expression, out);
        }
        Expression::StaticMemberExpression(sm) => collect_calls_expr(&sm.object, out),
        Expression::UpdateExpression(_) | Expression::Identifier(_) => {}
        Expression::ParenthesizedExpression(pe) => collect_calls_expr(&pe.expression, out),
        _ => {}
    }
}

pub(crate) fn collect_calls_stmt(s: &Statement<'_>, out: &mut HashSet<String>) {
    match s {
        Statement::ExpressionStatement(es) => collect_calls_expr(&es.expression, out),
        Statement::VariableDeclaration(d) => {
            for v in d.declarations.iter() {
                if let Some(init) = &v.init {
                    collect_calls_expr(init, out);
                }
            }
        }
        Statement::ReturnStatement(rs) => {
            if let Some(a) = &rs.argument {
                collect_calls_expr(a, out);
            }
        }
        Statement::IfStatement(is) => {
            collect_calls_expr(&is.test, out);
            collect_calls_stmt(&is.consequent, out);
            if let Some(a) = &is.alternate {
                collect_calls_stmt(a, out);
            }
        }
        Statement::WhileStatement(w) => {
            collect_calls_expr(&w.test, out);
            collect_calls_stmt(&w.body, out);
        }
        Statement::ForStatement(f) => {
            if let Some(init) = &f.init {
                if let Some(e) = init.as_expression() {
                    collect_calls_expr(e, out);
                } else if let ForStatementInit::VariableDeclaration(d) = init {
                    for v in d.declarations.iter() {
                        if let Some(i) = &v.init {
                            collect_calls_expr(i, out);
                        }
                    }
                }
            }
            if let Some(t) = &f.test {
                collect_calls_expr(t, out);
            }
            if let Some(u) = &f.update {
                collect_calls_expr(u, out);
            }
            collect_calls_stmt(&f.body, out);
        }
        Statement::BlockStatement(b) => {
            for s in b.body.iter() {
                collect_calls_stmt(s, out);
            }
        }
        _ => {}
    }
}

pub(crate) fn stmt_name(s: &Statement<'_>) -> &'static str {
    match s {
        Statement::VariableDeclaration(_) => "VariableDeclaration",
        Statement::FunctionDeclaration(_) => "FunctionDeclaration",
        Statement::BlockStatement(_) => "BlockStatement",
        Statement::ExpressionStatement(_) => "ExpressionStatement",
        Statement::ReturnStatement(_) => "ReturnStatement",
        Statement::IfStatement(_) => "IfStatement",
        Statement::WhileStatement(_) => "WhileStatement",
        Statement::ForStatement(_) => "ForStatement",
        Statement::ClassDeclaration(_) => "ClassDeclaration",
        Statement::SwitchStatement(_) => "SwitchStatement",
        Statement::TryStatement(_) => "TryStatement",
        _ => "other",
    }
}

pub(crate) fn expr_name(e: &Expression<'_>) -> &'static str {
    match e {
        Expression::NumericLiteral(_) => "NumericLiteral",
        Expression::BooleanLiteral(_) => "BooleanLiteral",
        Expression::Identifier(_) => "Identifier",
        Expression::BinaryExpression(_) => "BinaryExpression",
        Expression::CallExpression(_) => "CallExpression",
        _ => "other",
    }
}
