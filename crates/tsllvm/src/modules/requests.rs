//! Extract runtime module requests and linkable exports from a parsed source.

use oxc_ast::ast::*;
use oxc_ast_visit::{Visit, walk};
use oxc_span::GetSpan;
use oxc_syntax::operator::BinaryOperator;

use super::*;

type Result<T> = std::result::Result<T, Vec<String>>;

pub(super) fn collect(
    graph: &mut Graph,
    id: ModuleId,
    program: &Program<'_>,
    scope: &Scoping,
) -> Result<Record> {
    let mut record = Record::default();
    if program.source_type.is_commonjs() {
        record.wrapper = commonjs::inspect(program, scope);
    }
    for stmt in &program.body {
        match stmt {
            Statement::ImportDeclaration(decl) if decl.import_kind.is_value() => {
                let target = request(
                    graph,
                    id,
                    &mut record,
                    &decl.source,
                    decl.with_clause.is_some() || decl.phase.is_some(),
                )?;
                for spec in decl.specifiers.iter().flatten() {
                    let (local, name) = match spec {
                        ImportDeclarationSpecifier::ImportSpecifier(s)
                            if s.import_kind.is_value() =>
                        {
                            (&s.local, Some(s.imported.name().to_string()))
                        }
                        ImportDeclarationSpecifier::ImportSpecifier(_) => continue,
                        ImportDeclarationSpecifier::ImportDefaultSpecifier(s) => {
                            (&s.local, Some("default".into()))
                        }
                        ImportDeclarationSpecifier::ImportNamespaceSpecifier(s) => (&s.local, None),
                    };
                    record.imports.insert(
                        local.symbol_id.get().expect("semantic ran"),
                        Import {
                            module: target,
                            name,
                            span: spec.span(),
                        },
                    );
                }
            }
            Statement::ExportDeclaration(decl) => match &decl.declaration {
                Declaration::VariableDeclaration(d) => {
                    for item in &d.declarations {
                        let BindingPattern::BindingIdentifier(local) = &item.id else {
                            return Err(graph.error(
                                id,
                                item.span,
                                "not supported yet: exported destructuring declaration",
                            ));
                        };
                        local_export(
                            &mut record,
                            id,
                            scope,
                            local,
                            local.name.to_string(),
                            local.span,
                        );
                    }
                }
                Declaration::FunctionDeclaration(f) if f.body.is_some() => {
                    let local = f.id.as_ref().expect("named declaration");
                    local_export(
                        &mut record,
                        id,
                        scope,
                        local,
                        local.name.to_string(),
                        local.span,
                    );
                }
                Declaration::FunctionDeclaration(_)
                | Declaration::TSInterfaceDeclaration(_)
                | Declaration::TSTypeAliasDeclaration(_) => {}
                other => {
                    return Err(graph.error(
                        id,
                        other.span(),
                        "not supported yet: this export declaration",
                    ));
                }
            },
            Statement::ExportNamedDeclaration(decl) if decl.export_kind.is_value() => {
                for spec in &decl.specifiers {
                    if !spec.export_kind.is_value() {
                        continue;
                    }
                    let ModuleExportName::IdentifierReference(local) = &spec.local else {
                        unreachable!()
                    };
                    let sym = reference(scope, local).ok_or_else(|| {
                        graph.error(
                            id,
                            local.span,
                            &format!("exported binding {} is not defined", local.name),
                        )
                    })?;
                    if scope.symbol_flags(sym).is_type() && !scope.symbol_flags(sym).is_value() {
                        return Err(graph.error(
                            id,
                            local.span,
                            "type-only export requires the `type` modifier",
                        ));
                    }
                    let binding = Graph::local_binding(id, sym, scope);
                    record.exports.insert(
                        spec.exported.name().to_string(),
                        (Export::Local(sym, binding), spec.span),
                    );
                }
            }
            Statement::ExportFromDeclaration(decl) if decl.export_kind.is_value() => {
                let target = request(
                    graph,
                    id,
                    &mut record,
                    &decl.source,
                    decl.with_clause.is_some(),
                )?;
                for spec in &decl.specifiers {
                    if spec.export_kind.is_value() {
                        record.exports.insert(
                            spec.exported.name().to_string(),
                            (
                                Export::Indirect(target, spec.local.name().to_string()),
                                spec.span,
                            ),
                        );
                    }
                }
            }
            Statement::ExportAllDeclaration(decl) if decl.export_kind.is_value() => {
                let target = request(
                    graph,
                    id,
                    &mut record,
                    &decl.source,
                    decl.with_clause.is_some(),
                )?;
                if let Some(exported) = &decl.exported {
                    record.exports.insert(
                        exported.name().to_string(),
                        (Export::Namespace(target), decl.span),
                    );
                } else {
                    record.stars.push(target);
                }
            }
            Statement::ExportDefaultDeclaration(decl) => match &decl.declaration {
                ExportDefaultDeclarationKind::FunctionDeclaration(f) if f.id.is_some() => {
                    local_export(
                        &mut record,
                        id,
                        scope,
                        f.id.as_ref().unwrap(),
                        "default".into(),
                        decl.span,
                    );
                }
                ExportDefaultDeclarationKind::ClassDeclaration(_) => {
                    return Err(graph.error(
                        id,
                        decl.span,
                        "not supported yet: default class export",
                    ));
                }
                ExportDefaultDeclarationKind::TSInterfaceDeclaration(_) => {}
                kind => {
                    let lexical =
                        !matches!(kind, ExportDefaultDeclarationKind::FunctionDeclaration(_));
                    record
                        .exports
                        .insert("default".into(), (Export::Default { lexical }, decl.span));
                }
            },
            _ => {}
        }
    }
    let mut scan = Calls {
        graph,
        id,
        scope,
        error: Ok(()),
        requires: HashMap::new(),
    };
    scan.visit_program(program);
    scan.error?;
    record.requires = scan.requires;
    Ok(record)
}

fn local_export(
    record: &mut Record,
    id: ModuleId,
    scope: &Scoping,
    local: &BindingIdentifier<'_>,
    name: String,
    span: Span,
) {
    let sym = local.symbol_id.get().expect("semantic ran");
    record.exports.insert(
        name,
        (
            Export::Local(sym, Graph::local_binding(id, sym, scope)),
            span,
        ),
    );
}

fn request(
    graph: &mut Graph,
    id: ModuleId,
    record: &mut Record,
    source: &StringLiteral<'_>,
    attributes: bool,
) -> Result<ModuleId> {
    if attributes {
        return Err(graph.error(
            id,
            source.span,
            "not supported yet: import attributes or phased imports",
        ));
    }
    let name = source.value.as_str().ok_or_else(|| {
        graph.error(
            id,
            source.span,
            "not supported yet: module specifier with a lone surrogate",
        )
    })?;
    let target = graph.request(id, name, source.span, Mode::Import)?;
    record.dependencies.push(target);
    Ok(target)
}

fn reference(scope: &Scoping, id: &IdentifierReference<'_>) -> Option<SymbolId> {
    scope.get_reference(id.reference_id.get()?).symbol_id()
}

struct Calls<'g, 's> {
    graph: &'g mut Graph,
    id: ModuleId,
    scope: &'s Scoping,
    error: Result<()>,
    requires: HashMap<u32, ModuleId>,
}

impl<'a> Visit<'a> for Calls<'_, '_> {
    fn visit_import_expression(&mut self, import: &ImportExpression<'a>) {
        if self.error.is_err() {
            return;
        }
        let Some(specifiers) = static_strings(&import.source) else {
            self.error = Err(self.graph.error(
                self.id,
                import.span,
                "dynamic import() has no statically resolvable specifier (closed-world build, D11)",
            ));
            return;
        };
        for specifier in &specifiers {
            if let Err(e) = self
                .graph
                .request(self.id, specifier, import.span, Mode::Import)
            {
                self.error = Err(e);
                return;
            }
        }
        self.error = Err(self.graph.error(
            self.id,
            import.span,
            &format!(
                "not supported yet: dynamic import() of {} requires Promise support",
                specifiers
                    .iter()
                    .map(|name| format!("{name:?}"))
                    .collect::<Vec<_>>()
                    .join(", ")
            ),
        ));
    }

    fn visit_call_expression(&mut self, call: &CallExpression<'a>) {
        if self.error.is_err() {
            return;
        }
        if self.graph.source(self.id).kind.is_commonjs()
            && let Expression::Identifier(id) = call.callee.without_parentheses()
            && id.name == "require"
            && reference(self.scope, id).is_none()
        {
            let [argument] = call.arguments.as_slice() else {
                self.error = Err(self.graph.error(
                    self.id,
                    call.span,
                    "require() needs one static specifier",
                ));
                return;
            };
            let Argument::StringLiteral(specifier) = argument else {
                self.error = Err(self.graph.error(
                    self.id,
                    call.span,
                    "not supported yet: require() with a non-literal specifier",
                ));
                return;
            };
            let Some(name) = specifier.value.as_str() else {
                self.error = Err(self.graph.error(
                    self.id,
                    specifier.span,
                    "not supported yet: module specifier with a lone surrogate",
                ));
                return;
            };
            match self.graph.request(self.id, name, call.span, Mode::Require) {
                Ok(target) => {
                    self.requires.insert(call.span.start, target);
                }
                Err(e) => self.error = Err(e),
            }
        } else {
            walk::walk_call_expression(self, call);
        }
    }
}

/// Finite alternatives can be propagated through templates and concatenation.
fn static_strings(expr: &Expression<'_>) -> Option<Vec<String>> {
    let concat = |prefix: Vec<String>, suffix: Vec<String>| {
        let count = prefix.len().checked_mul(suffix.len())?;
        if count > 4096 {
            return None;
        }
        Some(
            prefix
                .iter()
                .flat_map(|a| suffix.iter().map(move |b| format!("{a}{b}")))
                .collect(),
        )
    };
    match expr.without_parentheses() {
        Expression::StringLiteral(s) => Some(vec![s.value.as_str()?.to_owned()]),
        Expression::ConditionalExpression(c) => {
            let mut result = static_strings(&c.consequent)?;
            result.extend(static_strings(&c.alternate)?);
            result.sort_unstable();
            result.dedup();
            Some(result)
        }
        Expression::BinaryExpression(b) if b.operator == BinaryOperator::Addition => {
            concat(static_strings(&b.left)?, static_strings(&b.right)?)
        }
        Expression::TemplateLiteral(t) => {
            let mut result = vec![String::new()];
            for (i, quasi) in t.quasis.iter().enumerate() {
                result = concat(result, vec![quasi.value.cooked?.as_str()?.to_owned()])?;
                if let Some(expr) = t.expressions.get(i) {
                    result = concat(result, static_strings(expr)?)?;
                }
            }
            Some(result)
        }
        _ => None,
    }
}
