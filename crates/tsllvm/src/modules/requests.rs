//! Extract runtime module requests and linkable exports from a parsed source.

use oxc_ast::ast::*;
use oxc_ast_visit::{Visit, walk};
use oxc_span::GetSpan;

use super::*;

type Result<T> = std::result::Result<T, Vec<String>>;

pub(super) fn has_runtime_module_syntax(program: &Program<'_>) -> bool {
    program.body.iter().any(|stmt| match stmt {
        Statement::ImportDeclaration(decl) => decl.import_kind.is_value(),
        Statement::ExportDeclaration(decl) => {
            decl.export_kind().is_value()
                && !matches!(&decl.declaration, Declaration::FunctionDeclaration(f) if f.body.is_none())
                && !matches!(&decl.declaration, Declaration::TSEnumDeclaration(e) if e.declare)
        }
        Statement::ExportNamedDeclaration(decl) => decl.export_kind.is_value(),
        Statement::ExportFromDeclaration(decl) => decl.export_kind.is_value(),
        Statement::ExportAllDeclaration(decl) => decl.export_kind.is_value(),
        Statement::ExportDefaultDeclaration(decl) => match &decl.declaration {
            ExportDefaultDeclarationKind::TSInterfaceDeclaration(_) => false,
            ExportDefaultDeclarationKind::FunctionDeclaration(f) => f.body.is_some(),
            ExportDefaultDeclarationKind::ClassDeclaration(class) => !class.declare,
            _ => true,
        },
        _ => false,
    })
}

pub(super) fn collect(
    graph: &mut Graph<'_>,
    id: ModuleId,
    program: &Program<'_>,
    scope: &Scoping,
) -> Result<Record> {
    let mut record = Record::default();
    if program.source_type.is_commonjs() {
        record.wrapper = commonjs::inspect(program, scope);
        record.commonjs_exports = commonjs_exports::scan(program);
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
                        for local in item.id.get_binding_identifiers() {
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
                Declaration::ClassDeclaration(class) => {
                    let local = class.id.as_ref().expect("named declaration");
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
                Declaration::TSEnumDeclaration(decl) if decl.declare => {}
                Declaration::TSEnumDeclaration(decl) => {
                    return Err(graph.error(
                        id,
                        decl.span,
                        "not supported yet: TypeScript runtime enum declarations",
                    ));
                }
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
                ExportDefaultDeclarationKind::ClassDeclaration(class) if class.id.is_some() => {
                    local_export(
                        &mut record,
                        id,
                        scope,
                        class.id.as_ref().unwrap(),
                        "default".into(),
                        decl.span,
                    );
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
        aliases: program
            .source_type
            .is_commonjs()
            .then(|| require_analysis::Aliases::collect(program, &graph.source(id).file.path)),
        graph,
        id,
        scope,
        error: Ok(()),
        requires: HashMap::new(),
        require_resolutions: BTreeMap::new(),
        dynamic_imports: HashMap::new(),
    };
    scan.visit_program(program);
    scan.error?;
    record.wrapper.loader_observable |= scan.requires.values().any(|request| !request.direct);
    record.requires = scan.requires;
    record.require_resolutions = scan.require_resolutions;
    record.dynamic_imports = scan.dynamic_imports;
    record.references_eval = codegen::eval_script::references_eval(program, scope);
    record.observes_primitive_prototypes =
        codegen::intl_prototypes::observes_primitive_prototypes(program, scope);
    record.observes_intl_global = codegen::intl_prototypes::observes_intl_global(program, scope);
    record.observes_realm = record
        .dependencies
        .iter()
        .any(|dependency| graph.builtin(dependency.id))
        || record
            .dynamic_imports
            .values()
            .flatten()
            .any(|(_, target)| graph.builtin(*target))
        || codegen::intrinsics::observes_realm(program, scope, |span| {
            record
                .requires
                .get(&(span.start, span.end))
                .is_some_and(|request| {
                    request
                        .targets
                        .iter()
                        .filter_map(|(_, target)| target.target().copied())
                        .any(|target| graph.builtin(target))
                })
        });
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
    graph: &mut Graph<'_>,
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
    record.dependencies.push(StaticDependency {
        id: target,
        specifier: name.into(),
    });
    Ok(target)
}

fn reference(scope: &Scoping, id: &IdentifierReference<'_>) -> Option<SymbolId> {
    scope.get_reference(id.reference_id.get()?).symbol_id()
}

struct Calls<'g, 'm, 's, 'a> {
    graph: &'g mut Graph<'m>,
    id: ModuleId,
    scope: &'s Scoping,
    aliases: Option<require_analysis::Aliases<'a>>,
    error: Result<()>,
    requires: HashMap<(u32, u32), commonjs::Require>,
    require_resolutions: BTreeMap<String, RequireResolution<String>>,
    dynamic_imports: HashMap<(u32, u32), Vec<(String, ModuleId)>>,
}

impl<'a> Visit<'a> for Calls<'_, '_, '_, 'a> {
    fn visit_import_expression(&mut self, import: &ImportExpression<'a>) {
        if self.error.is_err() {
            return;
        }
        let specifiers =
            match dynamic::candidates(&import.source, &self.graph.source(self.id).file.path) {
                Ok(specifiers) => specifiers,
                Err(e) => {
                    self.error = Err(self.graph.error(self.id, import.span, &e));
                    return;
                }
            };
        if import.options.is_some() || import.phase.is_some() {
            self.error = Err(self.graph.error(
                self.id,
                import.span,
                "not supported yet: dynamic import attributes or phased imports",
            ));
            return;
        }
        let mut targets = Vec::new();
        for specifier in specifiers {
            match self
                .graph
                .request(self.id, &specifier, import.span, Mode::Import)
            {
                Ok(target) => targets.push((specifier, target)),
                Err(error) => {
                    self.error = Err(error);
                    return;
                }
            }
        }
        self.dynamic_imports
            .insert((import.span.start, import.span.end), targets);
        walk::walk_import_expression(self, import);
    }

    fn visit_call_expression(&mut self, call: &CallExpression<'a>) {
        if self.error.is_err() {
            return;
        }
        if let Some(aliases) = &self.aliases
            && let Some((operation, arguments)) = aliases.arguments(call, self.scope)
        {
            let argument = arguments.first().and_then(Argument::as_expression);
            let direct = commonjs::is_wrapper_require(&call.callee, self.scope)
                && !call.optional
                && arguments.len() == 1
                && argument
                    .and_then(dynamic::constant_specifier)
                    .is_some_and(|name| !name.is_empty());
            let mut targets = Vec::new();
            for name in argument
                .and_then(|expression| aliases.candidates(expression, self.scope, 0))
                .into_iter()
                .flatten()
            {
                match operation {
                    require_analysis::Operation::Load if name.is_empty() => {}
                    require_analysis::Operation::Load => {
                        match self.graph.require_request(self.id, &name, call.span) {
                            Ok(target) => targets.push((name, target)),
                            Err(error) => {
                                self.error = Err(error);
                                return;
                            }
                        }
                    }
                    require_analysis::Operation::Resolve => {
                        match self
                            .graph
                            .resolve_require_filename(self.id, &name, call.span)
                        {
                            Ok(path) => {
                                self.require_resolutions.insert(name, path);
                            }
                            Err(error) => {
                                self.error = Err(error);
                                return;
                            }
                        }
                    }
                }
            }
            if operation == require_analysis::Operation::Load {
                let direct = direct && targets.iter().all(|(_, target)| target.target().is_some());
                self.requires.insert(
                    (call.span.start, call.span.end),
                    commonjs::Require { targets, direct },
                );
            }
        }
        walk::walk_call_expression(self, call);
    }
}
