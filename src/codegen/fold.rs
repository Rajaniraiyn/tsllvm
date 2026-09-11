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

/// Bindings whose values may reach the heap (object/class/state
/// fields). Everything else is stack-promotable (autofree).
/// Conservative by design: shadowing across scopes may over-mark
/// (missed promotion, never unsoundness).
pub(crate) fn escape_scan_stmt(stmt: &Statement<'_>, out: &mut HashSet<String>) {
    match stmt {
        Statement::VariableDeclaration(d) => {
            for v in d.declarations.iter() {
                if let Some(e) = &v.init {
                    escape_scan_expr(e, false, out);
                }
            }
        }
        Statement::ExpressionStatement(es) => {
            escape_scan_expr(&es.expression, false, out);
        }
        Statement::ReturnStatement(r) => {
            if let Some(e) = &r.argument {
                escape_scan_expr(e, false, out);
            }
        }
        Statement::IfStatement(is) => {
            escape_scan_expr(&is.test, false, out);
            escape_scan_stmt(&is.consequent, out);
            if let Some(a) = &is.alternate {
                escape_scan_stmt(a, out);
            }
        }
        Statement::BlockStatement(b) => {
            for s in b.body.iter() {
                escape_scan_stmt(s, out);
            }
        }
        Statement::WhileStatement(w) => {
            escape_scan_expr(&w.test, false, out);
            escape_scan_stmt(&w.body, out);
        }
        Statement::ForStatement(f) => {
            if let Some(init) = &f.init {
                if let ForStatementInit::VariableDeclaration(d) = init {
                    for v in d.declarations.iter() {
                        if let Some(e) = &v.init {
                            escape_scan_expr(e, false, out);
                        }
                    }
                } else if let Some(e) = init.as_expression() {
                    escape_scan_expr(e, false, out);
                }
            }
            if let Some(t) = &f.test {
                escape_scan_expr(t, false, out);
            }
            if let Some(u) = &f.update {
                escape_scan_expr(u, false, out);
            }
            escape_scan_stmt(&f.body, out);
        }
        Statement::ForOfStatement(f) => {
            escape_scan_expr(&f.right, false, out);
            escape_scan_stmt(&f.body, out);
        }
        // Exceptions: thrown values escape (they outlive the frame via
        // the payload globals); try/catch/finally bodies scan normally.
        Statement::ThrowStatement(t) => {
            escape_scan_expr(&t.argument, true, out);
        }
        Statement::TryStatement(t) => {
            for s in t.block.body.iter() {
                escape_scan_stmt(s, out);
            }
            if let Some(h) = &t.handler {
                for s in h.body.body.iter() {
                    escape_scan_stmt(s, out);
                }
            }
            if let Some(f) = &t.finalizer {
                for s in f.body.iter() {
                    escape_scan_stmt(s, out);
                }
            }
        }
        _ => {}
    }
}

/// `sink` = this value flows into heap storage (object/class/state
/// field). Identifiers in sink position mark their bindings escaped.
pub(crate) fn escape_scan_expr(e: &Expression<'_>, sink: bool, out: &mut HashSet<String>) {
    match e {
        Expression::Identifier(id) => {
            if sink {
                out.insert(id.name.as_str().to_string());
            }
        }
        Expression::ObjectExpression(o) => {
            // Object fields always heap-store their values.
            for p in o.properties.iter() {
                if let ObjectPropertyKind::ObjectProperty(prop) = p {
                    escape_scan_expr(&prop.value, true, out);
                }
            }
        }
        Expression::AssignmentExpression(ae) => {
            // `o.x = v` / `a[i] = v`: stores sink the RHS.
            let sinks = matches!(
                &ae.left,
                AssignmentTarget::StaticMemberExpression(_)
                    | AssignmentTarget::ComputedMemberExpression(_)
            );
            escape_scan_expr(&ae.right, sinks, out);
        }
        // `await` is transparent to escape (value flows through).
        Expression::AwaitExpression(ae) => escape_scan_expr(&ae.argument, sink, out),
        Expression::BinaryExpression(be) => {
            escape_scan_expr(&be.left, false, out);
            escape_scan_expr(&be.right, false, out);
        }
        Expression::LogicalExpression(le) => {
            escape_scan_expr(&le.left, false, out);
            escape_scan_expr(&le.right, false, out);
        }
        Expression::UnaryExpression(ue) => escape_scan_expr(&ue.argument, false, out),
        Expression::CallExpression(ce) => {
            escape_scan_expr(&ce.callee, false, out);
            for a in ce.arguments.iter() {
                if let Some(ae) = a.as_expression() {
                    // Calls take f64 or read refs (console) — transparent.
                    escape_scan_expr(ae, false, out);
                }
            }
        }
        Expression::ArrayExpression(arr) => {
            // f64 backing: elements can't hold refs — transparent.
            for el in arr.elements.iter() {
                if let Some(ae) = el.as_expression() {
                    escape_scan_expr(ae, false, out);
                } else if let ArrayExpressionElement::SpreadElement(s) = el {
                    escape_scan_expr(&s.argument, false, out);
                }
            }
        }
        Expression::ConditionalExpression(ce) => {
            escape_scan_expr(&ce.test, false, out);
            escape_scan_expr(&ce.consequent, sink, out);
            escape_scan_expr(&ce.alternate, sink, out);
        }
        Expression::ParenthesizedExpression(p) => {
            escape_scan_expr(&p.expression, sink, out);
        }
        Expression::UpdateExpression(_) => {}
        Expression::ComputedMemberExpression(cm) => {
            escape_scan_expr(&cm.object, false, out);
            escape_scan_expr(&cm.expression, false, out);
        }
        Expression::StaticMemberExpression(sm) => {
            escape_scan_expr(&sm.object, false, out);
        }
        _ => {}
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
                    // Bare identifiers passed as arguments may be callbacks
                    // (`.then(cb)`, `setTimeout(cb)`) — keep them alive.
                    if let Expression::Identifier(id) = ae {
                        out.insert(id.name.as_str().to_string());
                    }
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
        Expression::UnaryExpression(ue) => {
            // `typeof f` classifies declarations — keep the referent alive.
            if ue.operator == oxc_syntax::operator::UnaryOperator::Typeof {
                if let Expression::Identifier(id) = &ue.argument {
                    out.insert(id.name.as_str().to_string());
                    return;
                }
            }
            collect_calls_expr(&ue.argument, out);
        }
        Expression::ConditionalExpression(ce) => {
            collect_calls_expr(&ce.test, out);
            collect_calls_expr(&ce.consequent, out);
            collect_calls_expr(&ce.alternate, out);
        }
        Expression::AssignmentExpression(ae) => collect_calls_expr(&ae.right, out),
        Expression::AwaitExpression(ae) => collect_calls_expr(&ae.argument, out),
        Expression::ChainExpression(ce) => match &ce.expression {
            ChainElement::CallExpression(c) => {
                if let Expression::Identifier(id) = &c.callee {
                    out.insert(id.name.as_str().to_string());
                }
                for a in c.arguments.iter() {
                    if let Some(ae) = a.as_expression() {
                        collect_calls_expr(ae, out);
                    }
                }
            }
            ChainElement::StaticMemberExpression(sm) => {
                collect_calls_expr(&sm.object, out);
            }
            ChainElement::ComputedMemberExpression(cm) => {
                collect_calls_expr(&cm.object, out);
                collect_calls_expr(&cm.expression, out);
            }
            _ => {}
        },
        Expression::ImportExpression(ie) => {
            collect_calls_expr(&ie.source, out);
            if let Some(o) = &ie.options {
                collect_calls_expr(o, out);
            }
        }
        Expression::YieldExpression(y) => {
            if let Some(a) = &y.argument {
                collect_calls_expr(a, out);
            }
        }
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
        // Bare references keep functions alive as values (`let g = foo`,
        // `return foo`, `f = bar`): filtered to declared functions by the
        // caller, so plain variables cost nothing.
        Expression::Identifier(id) => {
            out.insert(id.name.as_str().to_string());
        }
        Expression::UpdateExpression(_) => {}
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
        Statement::ThrowStatement(t) => collect_calls_expr(&t.argument, out),
        Statement::TryStatement(t) => {
            for s in t.block.body.iter() {
                collect_calls_stmt(s, out);
            }
            if let Some(h) = &t.handler {
                for s in h.body.body.iter() {
                    collect_calls_stmt(s, out);
                }
            }
            if let Some(f) = &t.finalizer {
                for s in f.body.iter() {
                    collect_calls_stmt(s, out);
                }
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
        Statement::DoWhileStatement(_) => "DoWhileStatement",
        Statement::ForOfStatement(_) => "ForOfStatement",
        Statement::ForInStatement(_) => "ForInStatement",
        Statement::TSEnumDeclaration(_) => "TSEnumDeclaration",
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
