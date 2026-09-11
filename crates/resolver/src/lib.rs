//! OXC parsing, semantic analysis, and lowering into owned [`ts_hir`] nodes.

use std::{collections::HashMap, error::Error, fmt};

use oxc_allocator::Allocator;
use oxc_ast::ast::{
    ArrowFunctionBody, ArrowFunctionExpression, AssignmentOperator as OxcAssignment,
    AssignmentTarget, BindingPattern, Expression, ForStatementInit, FormalParameters, Function,
    FunctionBody, IdentifierReference, ObjectPropertyKind, PropertyKind as OxcPropertyKind,
    SimpleAssignmentTarget, Statement, VariableDeclaration, VariableDeclarationKind,
};
use oxc_parser::Parser;
use oxc_semantic::{Scoping, SemanticBuilder};
use oxc_span::{GetSpan, SourceType};
use oxc_syntax::{
    operator::{
        BinaryOperator as OxcBinary, LogicalOperator as OxcLogical, UnaryOperator as OxcUnary,
        UpdateOperator as OxcUpdate,
    },
    scope::{ScopeFlags as OxcScopeFlags, ScopeId as OxcScopeId},
    symbol::{SymbolFlags, SymbolId},
};
use ts_hir::{
    ArrayElement, AssignmentOperator, BinaryOperator, Binding, BindingId, BindingKind,
    BindingReference, CallArgument, CatchClause as HirCatchClause, ExpressionId, ExpressionKind,
    FunctionFlags, Label, LabelId, LogicalOperator, MemberProperty, ModuleId, ObjectElement,
    ObjectKey, Program, PropertyKind, Reference, ReferenceAccess, Scope, ScopeFlags, ScopeId,
    ScopeKind, SourceKind, Span, StatementId, StatementKind, UnaryOperator, UpdateOperator,
};

/// Parse and resolve one source module into owned HIR.
///
/// # Errors
///
/// Returns parser and semantic diagnostics, unsupported-lowering diagnostics,
/// or a HIR verification error.
pub fn resolve_source(source: &str, path: &str) -> Result<Program, ResolveError> {
    let source_type = SourceType::from_path(path).unwrap_or_else(|_| SourceType::ts());
    let source_kind = if source_type.is_module() {
        SourceKind::Module
    } else {
        SourceKind::Script
    };
    let allocator = Allocator::default();
    let parsed = Parser::new(&allocator, source, source_type).parse();
    if !parsed.diagnostics.is_empty() {
        return Err(ResolveError::diagnostics("parse", &parsed.diagnostics));
    }

    let semantic = SemanticBuilder::new_compiler().build(&parsed.program);
    if !semantic.diagnostics.is_empty() {
        return Err(ResolveError::diagnostics("semantic", &semantic.diagnostics));
    }

    let source_len = u32::try_from(source.len())
        .map_err(|_| ResolveError::new("source exceeds the HIR 4 GiB limit", None))?;
    let mut lowerer = Lowerer::new(path, source_len, source_kind, semantic.semantic.scoping())?;
    lowerer.lower_program(&parsed.program)?;
    lowerer
        .program
        .verify()
        .map_err(|error| ResolveError::new(format!("invalid HIR: {error}"), None))?;
    Ok(lowerer.program)
}

/// Owned frontend diagnostic.
#[derive(Debug, Eq, PartialEq)]
pub struct ResolveError {
    pub message: String,
    pub range: Option<(u32, u32)>,
}

impl ResolveError {
    fn new(message: impl Into<String>, range: Option<(u32, u32)>) -> Self {
        Self {
            message: message.into(),
            range,
        }
    }

    fn unsupported(kind: &str, span: oxc_span::Span) -> Self {
        Self::new(
            format!("{kind} is not represented in HIR yet"),
            Some((span.start, span.end)),
        )
    }

    fn diagnostics(stage: &str, diagnostics: &[oxc_diagnostics::OxcDiagnostic]) -> Self {
        let rendered = diagnostics
            .iter()
            .map(|diagnostic| format!("{diagnostic:?}"))
            .collect::<Vec<_>>()
            .join("\n");
        Self::new(format!("{stage} failed:\n{rendered}"), None)
    }
}

impl fmt::Display for ResolveError {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        if let Some((start, end)) = self.range {
            write!(formatter, "{} at {start}..{end}", self.message)
        } else {
            formatter.write_str(&self.message)
        }
    }
}

impl Error for ResolveError {}

struct Lowerer<'a> {
    program: Program,
    module: ModuleId,
    scopes: HashMap<OxcScopeId, ScopeId>,
    symbols: HashMap<SymbolId, BindingId>,
    scoping: &'a Scoping,
    current_scope: ScopeId,
    labels: Vec<(String, LabelId)>,
}

impl<'a> Lowerer<'a> {
    fn new(
        path: &str,
        source_len: u32,
        source_kind: SourceKind,
        scoping: &'a Scoping,
    ) -> Result<Self, ResolveError> {
        let mut program = Program::default();
        let mut scopes = HashMap::with_capacity(scoping.scopes_len());
        for scope_id in scoping.scope_descendants_from_root() {
            let parent = scoping
                .scope_parent_id(scope_id)
                .map(|parent| {
                    scopes.get(&parent).copied().ok_or_else(|| {
                        ResolveError::new("OXC returned a scope before its parent", None)
                    })
                })
                .transpose()?;
            let oxc_flags = scoping.scope_flags(scope_id);
            let scope = program.add_scope(Scope {
                parent,
                kind: scope_kind(oxc_flags),
                flags: ScopeFlags {
                    strict: oxc_flags.is_strict_mode(),
                    direct_eval: oxc_flags.contains_direct_eval(),
                    with: oxc_flags.is_with(),
                },
                bindings: Vec::new(),
            });
            scopes.insert(scope_id, scope);
        }

        let root = scopes
            .get(&scoping.root_scope_id())
            .copied()
            .ok_or_else(|| ResolveError::new("OXC omitted the root scope", None))?;
        let module = program.add_module(path.to_owned(), source_len, source_kind, root, Vec::new());
        let mut symbols = HashMap::new();
        for symbol_id in scoping.symbol_ids() {
            let flags = scoping.symbol_flags(symbol_id);
            if !flags.is_value() {
                continue;
            }
            let owner = scopes
                .get(&scoping.symbol_scope_id(symbol_id))
                .copied()
                .ok_or_else(|| ResolveError::new("symbol refers to an unknown scope", None))?;
            let span = scoping.symbol_span(symbol_id);
            let binding = program.add_binding(Binding {
                name: scoping.symbol_name(symbol_id).to_owned(),
                span: Span::new(module, span.start, span.end),
                scope: owner,
                kind: binding_kind(flags),
            });
            symbols.insert(symbol_id, binding);
        }

        Ok(Self {
            program,
            module,
            scopes,
            symbols,
            scoping,
            current_scope: root,
            labels: Vec::new(),
        })
    }

    fn lower_program(&mut self, program: &oxc_ast::ast::Program<'_>) -> Result<(), ResolveError> {
        let mut body = Vec::new();
        for statement in &program.body {
            body.extend(self.lower_statement(statement)?);
        }
        self.program.modules[self.module.index()].body = body;
        Ok(())
    }

    fn lower_statement(
        &mut self,
        statement: &Statement<'_>,
    ) -> Result<Vec<StatementId>, ResolveError> {
        let span = self.span(statement.span());
        let mut node_scope = self.current_scope;
        let kinds = match statement {
            Statement::EmptyStatement(_) => vec![StatementKind::Empty],
            Statement::ExpressionStatement(statement) => {
                vec![StatementKind::Expression(
                    self.lower_expression(&statement.expression)?,
                )]
            }
            Statement::BlockStatement(block) => {
                return Ok(vec![self.lower_block(block)?]);
            }
            Statement::VariableDeclaration(declaration) => {
                return self.lower_variable_declaration(declaration);
            }
            Statement::FunctionDeclaration(function) => {
                vec![StatementKind::Function(self.lower_function(function)?)]
            }
            Statement::ReturnStatement(statement) => vec![StatementKind::Return(
                statement
                    .argument
                    .as_ref()
                    .map(|argument| self.lower_expression(argument))
                    .transpose()?,
            )],
            Statement::IfStatement(statement) => vec![StatementKind::If {
                test: self.lower_expression(&statement.test)?,
                consequent: self.one_statement(&statement.consequent)?,
                alternate: statement
                    .alternate
                    .as_ref()
                    .map(|alternate| self.one_statement(alternate))
                    .transpose()?,
            }],
            Statement::WhileStatement(statement) => vec![StatementKind::While {
                test: self.lower_expression(&statement.test)?,
                body: self.one_statement(&statement.body)?,
            }],
            Statement::ForStatement(statement) => {
                let (scope, kind) = self.lower_for_statement(statement)?;
                node_scope = scope;
                vec![kind]
            }
            Statement::ThrowStatement(statement) => {
                vec![StatementKind::Throw(
                    self.lower_expression(&statement.argument)?,
                )]
            }
            Statement::LabeledStatement(statement) => {
                vec![self.lower_labeled_statement(statement)?]
            }
            Statement::TryStatement(statement) => vec![self.lower_try_statement(statement)?],
            Statement::BreakStatement(statement) => vec![StatementKind::Break(
                statement
                    .label
                    .as_ref()
                    .map(|label| self.resolve_label(label.name.as_str()))
                    .transpose()?,
            )],
            Statement::ContinueStatement(statement) => vec![StatementKind::Continue(
                statement
                    .label
                    .as_ref()
                    .map(|label| self.resolve_label(label.name.as_str()))
                    .transpose()?,
            )],
            Statement::TSTypeAliasDeclaration(_) | Statement::TSInterfaceDeclaration(_) => {
                Vec::new()
            }
            _ => return Err(ResolveError::unsupported("statement", statement.span())),
        };

        Ok(kinds
            .into_iter()
            .map(|kind| {
                self.program.add_statement(ts_hir::Statement {
                    span,
                    scope: node_scope,
                    kind,
                })
            })
            .collect())
    }

    fn one_statement(&mut self, statement: &Statement<'_>) -> Result<StatementId, ResolveError> {
        let lowered = self.lower_statement(statement)?;
        match lowered.as_slice() {
            [statement] => Ok(*statement),
            [] => Ok(self.program.add_statement(ts_hir::Statement {
                span: self.span(statement.span()),
                scope: self.current_scope,
                kind: StatementKind::Empty,
            })),
            _ => Ok(self.program.add_statement(ts_hir::Statement {
                span: self.span(statement.span()),
                scope: self.current_scope,
                kind: StatementKind::Block(lowered),
            })),
        }
    }

    fn lower_labeled_statement(
        &mut self,
        statement: &oxc_ast::ast::LabeledStatement<'_>,
    ) -> Result<StatementKind, ResolveError> {
        let label = self.program.add_label(Label {
            name: statement.label.name.to_string(),
            span: self.span(statement.label.span),
            scope: self.current_scope,
            target: None,
        });
        let body = self.with_label(statement.label.name.as_str(), label, |lowerer| {
            lowerer.one_statement(&statement.body)
        })?;
        self.program.labels[label.index()].target = Some(body);
        Ok(StatementKind::Labeled { label, body })
    }

    fn lower_try_statement(
        &mut self,
        statement: &oxc_ast::ast::TryStatement<'_>,
    ) -> Result<StatementKind, ResolveError> {
        let body = self.lower_block(&statement.block)?;
        let catch = statement
            .handler
            .as_ref()
            .map(|catch| self.lower_catch_clause(catch))
            .transpose()?;
        let finally = statement
            .finalizer
            .as_ref()
            .map(|finally| self.lower_block(finally))
            .transpose()?;
        Ok(StatementKind::Try {
            body,
            catch,
            finally,
        })
    }

    fn lower_catch_clause(
        &mut self,
        catch: &oxc_ast::ast::CatchClause<'_>,
    ) -> Result<HirCatchClause, ResolveError> {
        let scope = self.scope(catch.scope_id())?;
        let binding = catch
            .param
            .as_ref()
            .map(|parameter| self.simple_binding(&parameter.pattern, BindingKind::Catch))
            .transpose()?;
        let body = self.lower_block(&catch.body)?;
        Ok(HirCatchClause {
            span: self.span(catch.span),
            scope,
            binding,
            body,
        })
    }

    fn resolve_label(&self, name: &str) -> Result<LabelId, ResolveError> {
        self.labels
            .iter()
            .rev()
            .find_map(|(candidate, label)| (candidate == name).then_some(*label))
            .ok_or_else(|| ResolveError::new(format!("unresolved label `{name}`"), None))
    }

    fn lower_variable_declaration(
        &mut self,
        declaration: &VariableDeclaration<'_>,
    ) -> Result<Vec<StatementId>, ResolveError> {
        if declaration.declare {
            return Ok(Vec::new());
        }
        let kind = match declaration.kind {
            VariableDeclarationKind::Var => BindingKind::Var,
            VariableDeclarationKind::Let => BindingKind::Let,
            VariableDeclarationKind::Const => BindingKind::Const,
            VariableDeclarationKind::Using | VariableDeclarationKind::AwaitUsing => {
                return Err(ResolveError::unsupported(
                    "using declaration",
                    declaration.span,
                ));
            }
        };
        declaration
            .declarations
            .iter()
            .map(|declarator| {
                let binding = self.simple_binding(&declarator.id, kind)?;
                let init = declarator
                    .init
                    .as_ref()
                    .map(|expression| self.lower_expression(expression))
                    .transpose()?;
                Ok(self.program.add_statement(ts_hir::Statement {
                    span: self.span(declarator.span),
                    scope: self.current_scope,
                    kind: StatementKind::Variable { binding, init },
                }))
            })
            .collect()
    }

    fn lower_for_initializer(
        &mut self,
        initializer: &ForStatementInit<'_>,
    ) -> Result<Vec<StatementId>, ResolveError> {
        if let ForStatementInit::VariableDeclaration(declaration) = initializer {
            return self.lower_variable_declaration(declaration);
        }
        let expression = initializer
            .as_expression()
            .ok_or_else(|| ResolveError::unsupported("for initializer", initializer.span()))?;
        let expression = self.lower_expression(expression)?;
        Ok(vec![self.program.add_statement(ts_hir::Statement {
            span: self.span(initializer.span()),
            scope: self.current_scope,
            kind: StatementKind::Expression(expression),
        })])
    }

    fn lower_block(
        &mut self,
        block: &oxc_ast::ast::BlockStatement<'_>,
    ) -> Result<StatementId, ResolveError> {
        let scope = self.scope(block.scope_id())?;
        let children = self.in_scope(scope, |lowerer| {
            let mut children = Vec::new();
            for statement in &block.body {
                children.extend(lowerer.lower_statement(statement)?);
            }
            Ok(children)
        })?;
        Ok(self.program.add_statement(ts_hir::Statement {
            span: self.span(block.span),
            scope,
            kind: StatementKind::Block(children),
        }))
    }

    fn lower_for_statement(
        &mut self,
        statement: &oxc_ast::ast::ForStatement<'_>,
    ) -> Result<(ScopeId, StatementKind), ResolveError> {
        let scope = self.scope(statement.scope_id())?;
        let kind = self.in_scope(scope, |lowerer| {
            Ok(StatementKind::For {
                init: statement
                    .init
                    .as_ref()
                    .map(|init| lowerer.lower_for_initializer(init))
                    .transpose()?
                    .unwrap_or_default(),
                test: statement
                    .test
                    .as_ref()
                    .map(|test| lowerer.lower_expression(test))
                    .transpose()?,
                update: statement
                    .update
                    .as_ref()
                    .map(|update| lowerer.lower_expression(update))
                    .transpose()?,
                body: lowerer.one_statement(&statement.body)?,
            })
        })?;
        Ok((scope, kind))
    }

    fn lower_function(
        &mut self,
        function: &Function<'_>,
    ) -> Result<ts_hir::FunctionId, ResolveError> {
        let body = function
            .body
            .as_ref()
            .ok_or_else(|| ResolveError::unsupported("ambient function", function.span))?;
        let scope = self.scope(function.scope_id())?;
        let binding = function
            .id
            .as_ref()
            .map(|identifier| self.binding(identifier.symbol_id(), BindingKind::Function))
            .transpose()?;
        let parameters = self.lower_parameters(&function.params)?;
        let body_id = self.lower_function_body(body, scope)?;
        Ok(self.program.add_function(ts_hir::Function {
            name: function
                .id
                .as_ref()
                .map(|identifier| identifier.name.to_string()),
            span: self.span(function.span),
            scope,
            binding,
            parameters,
            body: body_id,
            flags: FunctionFlags {
                async_: function.r#async,
                generator: function.generator,
                arrow: false,
            },
        }))
    }

    fn lower_arrow(
        &mut self,
        arrow: &ArrowFunctionExpression<'_>,
    ) -> Result<ts_hir::FunctionId, ResolveError> {
        let scope = self.scope(arrow.scope_id())?;
        let parameters = self.lower_parameters(&arrow.params)?;
        let body = if let ArrowFunctionBody::FunctionBody(body) = &arrow.body {
            self.lower_function_body(body, scope)?
        } else {
            let expression = arrow.body.as_expression().ok_or_else(|| {
                ResolveError::unsupported("arrow function body", arrow.body.span())
            })?;
            let value = self.in_scope(scope, |lowerer| lowerer.lower_expression(expression))?;
            let return_statement = self.program.add_statement(ts_hir::Statement {
                span: self.span(expression.span()),
                scope,
                kind: StatementKind::Return(Some(value)),
            });
            self.program.add_statement(ts_hir::Statement {
                span: self.span(arrow.body.span()),
                scope,
                kind: StatementKind::Block(vec![return_statement]),
            })
        };
        Ok(self.program.add_function(ts_hir::Function {
            name: None,
            span: self.span(arrow.span),
            scope,
            binding: None,
            parameters,
            body,
            flags: FunctionFlags {
                async_: arrow.r#async,
                generator: false,
                arrow: true,
            },
        }))
    }

    fn lower_parameters(
        &mut self,
        parameters: &FormalParameters<'_>,
    ) -> Result<Vec<BindingId>, ResolveError> {
        if parameters.rest.is_some() {
            return Err(ResolveError::unsupported("rest parameter", parameters.span));
        }
        parameters
            .items
            .iter()
            .map(|parameter| {
                if parameter.initializer.is_some() {
                    return Err(ResolveError::unsupported(
                        "default parameter",
                        parameter.span,
                    ));
                }
                self.simple_binding(&parameter.pattern, BindingKind::Parameter)
            })
            .collect()
    }

    fn lower_function_body(
        &mut self,
        body: &FunctionBody<'_>,
        scope: ScopeId,
    ) -> Result<StatementId, ResolveError> {
        let statements = self.in_scope(scope, |lowerer| {
            let mut statements = Vec::new();
            for statement in &body.statements {
                statements.extend(lowerer.lower_statement(statement)?);
            }
            Ok(statements)
        })?;
        Ok(self.program.add_statement(ts_hir::Statement {
            span: self.span(body.span),
            scope,
            kind: StatementKind::Block(statements),
        }))
    }

    fn lower_expression(
        &mut self,
        expression: &Expression<'_>,
    ) -> Result<ExpressionId, ResolveError> {
        let span = self.span(expression.span());
        let kind = match expression {
            Expression::BooleanLiteral(literal) => ExpressionKind::Boolean(literal.value),
            Expression::NullLiteral(_) => ExpressionKind::Null,
            Expression::NumericLiteral(literal) => ExpressionKind::Number(literal.value),
            Expression::StringLiteral(literal) => ExpressionKind::String(literal.value.to_string()),
            Expression::Identifier(identifier) => {
                ExpressionKind::Binding(self.lower_reference(identifier)?)
            }
            Expression::UnaryExpression(expression) => ExpressionKind::Unary {
                operator: unary_operator(expression.operator),
                argument: self.lower_expression(&expression.argument)?,
            },
            Expression::BinaryExpression(expression) => ExpressionKind::Binary {
                operator: binary_operator(expression.operator),
                left: self.lower_expression(&expression.left)?,
                right: self.lower_expression(&expression.right)?,
            },
            Expression::LogicalExpression(expression) => ExpressionKind::Logical {
                operator: logical_operator(expression.operator),
                left: self.lower_expression(&expression.left)?,
                right: self.lower_expression(&expression.right)?,
            },
            Expression::AssignmentExpression(expression) => ExpressionKind::Assign {
                operator: assignment_operator(expression.operator),
                target: self.lower_assignment_target(&expression.left)?,
                value: self.lower_expression(&expression.right)?,
            },
            Expression::CallExpression(call) if !call.optional => self.lower_call(call)?,
            Expression::FunctionExpression(function) => {
                ExpressionKind::Function(self.lower_function(function)?)
            }
            Expression::ArrowFunctionExpression(arrow) => {
                ExpressionKind::Function(self.lower_arrow(arrow)?)
            }
            Expression::ComputedMemberExpression(member) => ExpressionKind::Member {
                object: self.lower_expression(&member.object)?,
                property: MemberProperty::Computed(self.lower_expression(&member.expression)?),
                optional: member.optional,
            },
            Expression::StaticMemberExpression(member) => ExpressionKind::Member {
                object: self.lower_expression(&member.object)?,
                property: MemberProperty::Static(member.property.name.to_string()),
                optional: member.optional,
            },
            Expression::UpdateExpression(expression) => ExpressionKind::Update {
                operator: update_operator(expression.operator),
                target: self.lower_simple_assignment_target(&expression.argument)?,
                prefix: expression.prefix,
            },
            Expression::ConditionalExpression(expression) => ExpressionKind::Conditional {
                test: self.lower_expression(&expression.test)?,
                consequent: self.lower_expression(&expression.consequent)?,
                alternate: self.lower_expression(&expression.alternate)?,
            },
            Expression::SequenceExpression(expression) => ExpressionKind::Sequence(
                expression
                    .expressions
                    .iter()
                    .map(|expression| self.lower_expression(expression))
                    .collect::<Result<Vec<_>, _>>()?,
            ),
            Expression::ArrayExpression(expression) => self.lower_array(expression)?,
            Expression::ObjectExpression(expression) => self.lower_object(expression)?,
            Expression::ParenthesizedExpression(expression) => {
                return self.lower_expression(&expression.expression);
            }
            Expression::TSAsExpression(expression) => {
                return self.lower_expression(&expression.expression);
            }
            Expression::TSSatisfiesExpression(expression) => {
                return self.lower_expression(&expression.expression);
            }
            Expression::TSTypeAssertion(expression) => {
                return self.lower_expression(&expression.expression);
            }
            Expression::TSNonNullExpression(expression) => {
                return self.lower_expression(&expression.expression);
            }
            Expression::TSInstantiationExpression(expression) => {
                return self.lower_expression(&expression.expression);
            }
            _ => return Err(ResolveError::unsupported("expression", expression.span())),
        };
        Ok(self.program.add_expression(ts_hir::Expression {
            span,
            scope: self.current_scope,
            kind,
        }))
    }

    fn lower_call(
        &mut self,
        call: &oxc_ast::ast::CallExpression<'_>,
    ) -> Result<ExpressionKind, ResolveError> {
        let callee = self.lower_expression(&call.callee)?;
        let mut arguments = Vec::with_capacity(call.arguments.len());
        for argument in &call.arguments {
            if let oxc_ast::ast::Argument::SpreadElement(spread) = argument {
                arguments.push(CallArgument::Spread(
                    self.lower_expression(&spread.argument)?,
                ));
            } else {
                let expression = argument
                    .as_expression()
                    .ok_or_else(|| ResolveError::unsupported("call argument", argument.span()))?;
                arguments.push(CallArgument::Value(self.lower_expression(expression)?));
            }
        }
        Ok(ExpressionKind::Call { callee, arguments })
    }

    fn lower_array(
        &mut self,
        array: &oxc_ast::ast::ArrayExpression<'_>,
    ) -> Result<ExpressionKind, ResolveError> {
        let mut elements = Vec::with_capacity(array.elements.len());
        for element in &array.elements {
            match element {
                oxc_ast::ast::ArrayExpressionElement::Elision(hole) => {
                    elements.push(ArrayElement::Hole(self.span(hole.span)));
                }
                oxc_ast::ast::ArrayExpressionElement::SpreadElement(spread) => {
                    elements.push(ArrayElement::Spread(
                        self.lower_expression(&spread.argument)?,
                    ));
                }
                _ => {
                    let value = element.as_expression().ok_or_else(|| {
                        ResolveError::unsupported("array element", element.span())
                    })?;
                    elements.push(ArrayElement::Value(self.lower_expression(value)?));
                }
            }
        }
        Ok(ExpressionKind::Array(elements))
    }

    fn lower_object(
        &mut self,
        object: &oxc_ast::ast::ObjectExpression<'_>,
    ) -> Result<ExpressionKind, ResolveError> {
        let mut elements = Vec::with_capacity(object.properties.len());
        for element in &object.properties {
            match element {
                ObjectPropertyKind::SpreadProperty(spread) => {
                    elements.push(ObjectElement::Spread(
                        self.lower_expression(&spread.argument)?,
                    ));
                }
                ObjectPropertyKind::ObjectProperty(property) => {
                    let key = if property.computed {
                        let expression = property.key.as_expression().ok_or_else(|| {
                            ResolveError::unsupported("computed object key", property.key.span())
                        })?;
                        ObjectKey::Computed(self.lower_expression(expression)?)
                    } else {
                        ObjectKey::Static(
                            property
                                .key
                                .static_name()
                                .ok_or_else(|| {
                                    ResolveError::unsupported("object key", property.key.span())
                                })?
                                .into_owned(),
                        )
                    };
                    elements.push(ObjectElement::Property {
                        key,
                        value: self.lower_expression(&property.value)?,
                        kind: property_kind(property.kind),
                        method: property.method,
                        shorthand: property.shorthand,
                    });
                }
            }
        }
        Ok(ExpressionKind::Object(elements))
    }

    fn lower_assignment_target(
        &mut self,
        target: &AssignmentTarget<'_>,
    ) -> Result<ExpressionId, ResolveError> {
        match target {
            AssignmentTarget::AssignmentTargetIdentifier(identifier) => {
                let span = self.span(identifier.span);
                let kind = ExpressionKind::Binding(self.lower_reference(identifier)?);
                Ok(self.program.add_expression(ts_hir::Expression {
                    span,
                    scope: self.current_scope,
                    kind,
                }))
            }
            AssignmentTarget::ComputedMemberExpression(member) => {
                self.lower_computed_member(member)
            }
            AssignmentTarget::StaticMemberExpression(member) => self.lower_static_member(member),
            _ => Err(ResolveError::unsupported(
                "assignment target",
                target.span(),
            )),
        }
    }

    fn lower_simple_assignment_target(
        &mut self,
        target: &SimpleAssignmentTarget<'_>,
    ) -> Result<ExpressionId, ResolveError> {
        match target {
            SimpleAssignmentTarget::AssignmentTargetIdentifier(identifier) => {
                let span = self.span(identifier.span);
                let kind = ExpressionKind::Binding(self.lower_reference(identifier)?);
                Ok(self.program.add_expression(ts_hir::Expression {
                    span,
                    scope: self.current_scope,
                    kind,
                }))
            }
            SimpleAssignmentTarget::ComputedMemberExpression(member) => {
                self.lower_computed_member(member)
            }
            SimpleAssignmentTarget::StaticMemberExpression(member) => {
                self.lower_static_member(member)
            }
            _ => Err(ResolveError::unsupported("update target", target.span())),
        }
    }

    fn lower_computed_member(
        &mut self,
        member: &oxc_ast::ast::ComputedMemberExpression<'_>,
    ) -> Result<ExpressionId, ResolveError> {
        let kind = ExpressionKind::Member {
            object: self.lower_expression(&member.object)?,
            property: MemberProperty::Computed(self.lower_expression(&member.expression)?),
            optional: member.optional,
        };
        Ok(self.program.add_expression(ts_hir::Expression {
            span: self.span(member.span),
            scope: self.current_scope,
            kind,
        }))
    }

    fn lower_static_member(
        &mut self,
        member: &oxc_ast::ast::StaticMemberExpression<'_>,
    ) -> Result<ExpressionId, ResolveError> {
        let kind = ExpressionKind::Member {
            object: self.lower_expression(&member.object)?,
            property: MemberProperty::Static(member.property.name.to_string()),
            optional: member.optional,
        };
        Ok(self.program.add_expression(ts_hir::Expression {
            span: self.span(member.span),
            scope: self.current_scope,
            kind,
        }))
    }

    fn lower_reference(
        &self,
        identifier: &IdentifierReference<'_>,
    ) -> Result<Reference, ResolveError> {
        let reference_id = identifier.reference_id();
        let reference = self.scoping.get_reference(reference_id);
        let target = match reference.symbol_id() {
            Some(symbol) => {
                BindingReference::Local(self.symbols.get(&symbol).copied().ok_or_else(|| {
                    ResolveError::new("value reference resolves to an omitted symbol", None)
                })?)
            }
            None => BindingReference::Global(identifier.name.to_string()),
        };
        let access = match (reference.is_read(), reference.is_write()) {
            (true, false) => ReferenceAccess::Read,
            (false, true) => ReferenceAccess::Write,
            (true, true) => ReferenceAccess::ReadWrite,
            (false, false) => {
                return Err(ResolveError::new(
                    "value reference has neither read nor write access",
                    Some((identifier.span.start, identifier.span.end)),
                ));
            }
        };
        Ok(Reference {
            target,
            scope: self.scope(reference.scope_id())?,
            access,
        })
    }

    fn simple_binding(
        &mut self,
        pattern: &BindingPattern<'_>,
        kind: BindingKind,
    ) -> Result<BindingId, ResolveError> {
        let BindingPattern::BindingIdentifier(identifier) = pattern else {
            return Err(ResolveError::unsupported("binding pattern", pattern.span()));
        };
        self.binding(identifier.symbol_id(), kind)
    }

    fn binding(&mut self, symbol: SymbolId, kind: BindingKind) -> Result<BindingId, ResolveError> {
        let binding = self
            .symbols
            .get(&symbol)
            .copied()
            .ok_or_else(|| ResolveError::new("binding symbol was omitted from HIR", None))?;
        self.program.bindings[binding.index()].kind = kind;
        Ok(binding)
    }

    fn scope(&self, scope: OxcScopeId) -> Result<ScopeId, ResolveError> {
        self.scopes
            .get(&scope)
            .copied()
            .ok_or_else(|| ResolveError::new("AST refers to an unknown scope", None))
    }

    const fn span(&self, span: oxc_span::Span) -> Span {
        Span::new(self.module, span.start, span.end)
    }

    fn in_scope<T>(
        &mut self,
        scope: ScopeId,
        lower: impl FnOnce(&mut Self) -> Result<T, ResolveError>,
    ) -> Result<T, ResolveError> {
        let previous = std::mem::replace(&mut self.current_scope, scope);
        let result = lower(self);
        self.current_scope = previous;
        result
    }

    fn with_label<T>(
        &mut self,
        name: &str,
        label: LabelId,
        lower: impl FnOnce(&mut Self) -> Result<T, ResolveError>,
    ) -> Result<T, ResolveError> {
        self.labels.push((name.to_owned(), label));
        let result = lower(self);
        self.labels.pop();
        result
    }
}

fn scope_kind(flags: OxcScopeFlags) -> ScopeKind {
    if flags.is_top() {
        ScopeKind::Module
    } else if flags.is_function() {
        ScopeKind::Function
    } else if flags.is_catch_clause() {
        ScopeKind::Catch
    } else {
        ScopeKind::Block
    }
}

fn binding_kind(flags: SymbolFlags) -> BindingKind {
    if flags.contains(SymbolFlags::Import) {
        BindingKind::Import
    } else if flags.is_class() {
        BindingKind::Class
    } else if flags.is_function() {
        BindingKind::Function
    } else if flags.is_catch_variable() {
        BindingKind::Catch
    } else if flags.is_const_variable() {
        BindingKind::Const
    } else if flags.is_block_scoped() {
        BindingKind::Let
    } else {
        BindingKind::Var
    }
}

const fn unary_operator(operator: OxcUnary) -> UnaryOperator {
    match operator {
        OxcUnary::UnaryPlus => UnaryOperator::Plus,
        OxcUnary::UnaryNegation => UnaryOperator::Minus,
        OxcUnary::LogicalNot => UnaryOperator::Not,
        OxcUnary::BitwiseNot => UnaryOperator::BitwiseNot,
        OxcUnary::Typeof => UnaryOperator::Typeof,
        OxcUnary::Void => UnaryOperator::Void,
        OxcUnary::Delete => UnaryOperator::Delete,
    }
}

const fn logical_operator(operator: OxcLogical) -> LogicalOperator {
    match operator {
        OxcLogical::And => LogicalOperator::And,
        OxcLogical::Or => LogicalOperator::Or,
        OxcLogical::Coalesce => LogicalOperator::Nullish,
    }
}

const fn binary_operator(operator: OxcBinary) -> BinaryOperator {
    match operator {
        OxcBinary::Addition => BinaryOperator::Add,
        OxcBinary::Subtraction => BinaryOperator::Subtract,
        OxcBinary::Multiplication => BinaryOperator::Multiply,
        OxcBinary::Division => BinaryOperator::Divide,
        OxcBinary::Remainder => BinaryOperator::Remainder,
        OxcBinary::Exponential => BinaryOperator::Exponent,
        OxcBinary::Equality => BinaryOperator::Equal,
        OxcBinary::Inequality => BinaryOperator::NotEqual,
        OxcBinary::StrictEquality => BinaryOperator::StrictEqual,
        OxcBinary::StrictInequality => BinaryOperator::StrictNotEqual,
        OxcBinary::LessThan => BinaryOperator::Less,
        OxcBinary::LessEqualThan => BinaryOperator::LessEqual,
        OxcBinary::GreaterThan => BinaryOperator::Greater,
        OxcBinary::GreaterEqualThan => BinaryOperator::GreaterEqual,
        OxcBinary::BitwiseAnd => BinaryOperator::BitAnd,
        OxcBinary::BitwiseOR => BinaryOperator::BitOr,
        OxcBinary::BitwiseXOR => BinaryOperator::BitXor,
        OxcBinary::ShiftLeft => BinaryOperator::ShiftLeft,
        OxcBinary::ShiftRight => BinaryOperator::ShiftRight,
        OxcBinary::ShiftRightZeroFill => BinaryOperator::ShiftRightUnsigned,
        OxcBinary::In => BinaryOperator::In,
        OxcBinary::Instanceof => BinaryOperator::Instanceof,
    }
}

const fn assignment_operator(operator: OxcAssignment) -> AssignmentOperator {
    match operator {
        OxcAssignment::Assign => AssignmentOperator::Assign,
        OxcAssignment::Addition => AssignmentOperator::Add,
        OxcAssignment::Subtraction => AssignmentOperator::Subtract,
        OxcAssignment::Multiplication => AssignmentOperator::Multiply,
        OxcAssignment::Division => AssignmentOperator::Divide,
        OxcAssignment::Remainder => AssignmentOperator::Remainder,
        OxcAssignment::Exponential => AssignmentOperator::Exponent,
        OxcAssignment::ShiftLeft => AssignmentOperator::ShiftLeft,
        OxcAssignment::ShiftRight => AssignmentOperator::ShiftRight,
        OxcAssignment::ShiftRightZeroFill => AssignmentOperator::ShiftRightUnsigned,
        OxcAssignment::BitwiseOR => AssignmentOperator::BitOr,
        OxcAssignment::BitwiseXOR => AssignmentOperator::BitXor,
        OxcAssignment::BitwiseAnd => AssignmentOperator::BitAnd,
        OxcAssignment::LogicalOr => AssignmentOperator::LogicalOr,
        OxcAssignment::LogicalAnd => AssignmentOperator::LogicalAnd,
        OxcAssignment::LogicalNullish => AssignmentOperator::Nullish,
    }
}

const fn update_operator(operator: OxcUpdate) -> UpdateOperator {
    match operator {
        OxcUpdate::Increment => UpdateOperator::Increment,
        OxcUpdate::Decrement => UpdateOperator::Decrement,
    }
}

const fn property_kind(kind: OxcPropertyKind) -> PropertyKind {
    match kind {
        OxcPropertyKind::Init => PropertyKind::Init,
        OxcPropertyKind::Get => PropertyKind::Get,
        OxcPropertyKind::Set => PropertyKind::Set,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn resolves_owned_function_graph() {
        let hir = resolve_source(
            "const offset = 2; function add(value: number) { return value + offset; } add(40);",
            "test.ts",
        )
        .unwrap();

        assert_eq!(hir.modules.len(), 1);
        assert_eq!(hir.functions.len(), 1);
        assert_eq!(hir.functions[0].parameters.len(), 1);
        assert_eq!(hir.bindings.len(), 3);
        assert!(hir.expressions.iter().any(|expression| matches!(
            expression.kind,
            ExpressionKind::Binding(Reference {
                target: BindingReference::Local(_),
                ..
            })
        )));
        hir.verify().unwrap();
    }

    #[test]
    fn preserves_unresolved_globals() {
        let hir = resolve_source("unknown(1);", "test.js").unwrap();
        assert!(hir.expressions.iter().any(|expression| matches!(
            &expression.kind,
            ExpressionKind::Binding(Reference {
                target: BindingReference::Global(name),
                ..
            }) if name == "unknown"
        )));
    }

    #[test]
    fn rejects_unsupported_syntax_instead_of_dropping_it() {
        let error = resolve_source("const value = /x/;", "test.js").unwrap_err();
        assert!(error.message.contains("expression is not represented"));
        assert!(error.range.is_some());
    }

    #[test]
    fn reports_semantic_early_errors() {
        let error = resolve_source("let value; let value;", "test.js").unwrap_err();
        assert!(error.message.starts_with("semantic failed:"));
    }

    #[test]
    fn retains_source_mode_and_reference_access() {
        let hir = resolve_source("let value; value = 1; value;", "test.cjs").unwrap();
        assert_eq!(hir.modules[0].kind, SourceKind::Script);
        assert!(hir.expressions.iter().any(|expression| matches!(
            expression.kind,
            ExpressionKind::Binding(Reference {
                access: ReferenceAccess::Write,
                ..
            })
        )));
        assert!(hir.expressions.iter().any(|expression| matches!(
            expression.kind,
            ExpressionKind::Binding(Reference {
                access: ReferenceAccess::Read,
                ..
            })
        )));

        let module = resolve_source("", "test.mjs").unwrap();
        assert_eq!(module.modules[0].kind, SourceKind::Module);
    }

    #[test]
    fn resolves_numeric_baseline_end_to_end() {
        let hir =
            resolve_source(include_str!("../../../benchmarks/numeric.ts"), "numeric.ts").unwrap();

        assert!(hir
            .statements
            .iter()
            .any(|statement| matches!(statement.kind, StatementKind::For { .. })));
        assert!(hir
            .expressions
            .iter()
            .any(|expression| matches!(expression.kind, ExpressionKind::Member { .. })));
        assert!(hir.expressions.iter().any(|expression| matches!(
            expression.kind,
            ExpressionKind::Assign {
                operator: AssignmentOperator::Add,
                ..
            }
        )));
        hir.verify().unwrap();
    }

    #[test]
    fn preserves_arrays_objects_holes_and_spreads() {
        let hir = resolve_source(
            "const tail = [3]; const values = [1, , 2, ...tail]; const object = { plain: 1, ['computed']: 2, ...source }; consume(...values);",
            "test.js",
        )
        .unwrap();

        assert!(hir.expressions.iter().any(|expression| matches!(
            &expression.kind,
            ExpressionKind::Array(elements)
                if elements.iter().any(|element| matches!(element, ArrayElement::Hole(_)))
                    && elements.iter().any(|element| matches!(element, ArrayElement::Spread(_)))
        )));
        assert!(hir.expressions.iter().any(|expression| matches!(
            &expression.kind,
            ExpressionKind::Object(elements)
                if elements.iter().any(|element| matches!(element, ObjectElement::Spread(_)))
                    && elements.iter().any(|element| matches!(
                        element,
                        ObjectElement::Property { key: ObjectKey::Computed(_), .. }
                    ))
        )));
        assert!(hir.expressions.iter().any(|expression| matches!(
            &expression.kind,
            ExpressionKind::Call { arguments, .. }
                if arguments.iter().any(|argument| matches!(argument, CallArgument::Spread(_)))
        )));
        hir.verify().unwrap();
    }

    #[test]
    fn lowers_concise_and_block_arrow_functions() {
        let hir = resolve_source(
            "const offset = 2; const concise = (value: number) => value + offset; const block = (value: number) => { return value; };",
            "test.ts",
        )
        .unwrap();

        assert_eq!(hir.functions.len(), 2);
        assert!(hir.functions.iter().all(|function| function.flags.arrow));
        assert!(hir
            .functions
            .iter()
            .all(|function| function.binding.is_none()));
        hir.verify().unwrap();
    }

    #[test]
    fn resolves_labeled_breaks_and_continues() {
        let hir = resolve_source(
            "outer: for (let i = 0; i < 2; i++) { inner: while (true) { continue outer; break inner; } break outer; }",
            "test.js",
        )
        .unwrap();

        assert_eq!(hir.labels.len(), 2);
        assert!(hir
            .statements
            .iter()
            .any(|statement| matches!(statement.kind, StatementKind::Continue(Some(_)))));
        assert_eq!(
            hir.statements
                .iter()
                .filter(|statement| matches!(statement.kind, StatementKind::Break(Some(_))))
                .count(),
            2
        );
        hir.verify().unwrap();
    }

    #[test]
    fn preserves_try_catch_finally_and_catch_scope() {
        let hir = resolve_source(
            "function run() { try { throw 'failure'; } catch (error) { return error; } finally { cleanup(); } } try {} finally { cleanup(); }",
            "test.js",
        )
        .unwrap();

        let catches = hir
            .statements
            .iter()
            .filter_map(|statement| match &statement.kind {
                StatementKind::Try {
                    catch: Some(catch), ..
                } => Some(catch),
                _ => None,
            })
            .collect::<Vec<_>>();
        assert_eq!(catches.len(), 1);
        let binding = catches[0].binding.unwrap();
        assert_eq!(hir.bindings[binding.index()].kind, BindingKind::Catch);
        assert!(hir.bindings[binding.index()].scope.index() >= catches[0].scope.index());
        assert_eq!(
            hir.statements
                .iter()
                .filter(|statement| matches!(
                    statement.kind,
                    StatementKind::Try {
                        finally: Some(_),
                        ..
                    }
                ))
                .count(),
            2
        );
        hir.verify().unwrap();
    }
}
