//! Ahead-of-time compilation of source passed to CreateDynamicFunction.
use oxc_allocator::Allocator;
use oxc_span::SourceType;

use super::*;

#[derive(Clone)]
pub(super) struct ScriptGlobal {
    pub(super) slot: String,
    pub(super) lexical: bool,
    pub(super) konst: bool,
}

#[derive(Clone, Default)]
pub(super) struct DynamicScope {
    globals: HashMap<String, ScriptGlobal>,
}

impl Module<'_, '_> {
    pub(super) fn exposes_script_bindings(&self) -> bool {
        self.script_goal
            && self
                .scoping
                .root_unresolved_references()
                .contains_key("Function")
    }

    fn dynamic_scope(&self) -> DynamicScope {
        self.dynamic_scope.clone().unwrap_or_else(|| {
            let mut scope = DynamicScope::default();
            if self.script_goal {
                for (&id, binding) in &self.bindings {
                    if let Binding::Global {
                        name,
                        lexical,
                        konst,
                        ..
                    } = binding
                    {
                        scope.globals.insert(
                            self.scoping.symbol_name(id).into(),
                            ScriptGlobal {
                                slot: name.clone(),
                                lexical: *lexical,
                                konst: *konst,
                            },
                        );
                    }
                }
            }
            scope
        })
    }
}

const HEAD: &str = "(function(";
const BODY: &str = "\n) {\n";

fn function_source(params: &str, body: &str) -> String {
    format!("{HEAD}{params}{BODY}{body}\n}})")
}

fn function_expression<'p, 'a>(program: &'p Program<'a>) -> Option<&'p Function<'a>> {
    let [Statement::ExpressionStatement(stmt)] = program.body.as_slice() else {
        return None;
    };
    match unwrap(&stmt.expression) {
        Expression::FunctionExpression(function) => Some(function),
        _ => None,
    }
}

fn parts_are_delimited(program: &Program<'_>, params: &str, body: &str) -> bool {
    function_expression(program).is_some_and(|f| {
        let body_start = HEAD.len() + params.len() + BODY.len() - 2;
        f.params.span.end as usize == HEAD.len() + params.len() + 2
            && f.body.as_ref().is_some_and(|b| {
                b.span.start as usize == body_start
                    && b.span.end as usize == body_start + body.len() + 4
            })
    })
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum SyntaxContext {
    Parameters,
    Body,
    DuplicateParameter,
}

// Translate diagnostics whose wording is observable through SyntaxError.message.
fn syntax_message(
    diagnostic: &str,
    source: &str,
    token: Span,
    context: SyntaxContext,
) -> Option<String> {
    if let Some(name) = diagnostic
        .strip_prefix("Identifier `")
        .and_then(|message| message.strip_suffix("` has already been declared"))
    {
        return Some(if context == SyntaxContext::DuplicateParameter {
            "Duplicate parameter name not allowed in this context".into()
        } else {
            format!("Identifier '{name}' has already been declared")
        });
    }
    if diagnostic.starts_with("'super' can only")
        || diagnostic.starts_with("Super calls are not permitted")
    {
        return Some("'super' keyword unexpected here".into());
    }
    let message = match diagnostic {
        "Illegal 'use strict' directive in function with non-simple parameter list"
        | "Missing initializer in const declaration" => diagnostic,
        "A rest parameter must be last in a parameter list" => {
            "Rest parameter must be last formal parameter"
        }
        "'with' statements are not allowed" => "Strict mode code may not include a with statement",
        "'import statement' declaration can only be used at the top level of a module" => {
            "Cannot use import statement outside a module"
        }
        "Missing catch or finally clause" => "Missing catch or finally after try",
        "Unterminated multiline comment" if context == SyntaxContext::Parameters => {
            "Arg string terminates parameters early"
        }
        "Unterminated string" | "Unterminated multiline comment" => "Invalid or unexpected token",
        _ if diagnostic.starts_with("Invalid Character `") => "Invalid or unexpected token",
        _ if context == SyntaxContext::Parameters
            && (diagnostic.starts_with("Expected `)`")
                || diagnostic.starts_with("Expected `,` or `)`")) =>
        {
            "Arg string terminates parameters early"
        }
        _ if diagnostic == "Unexpected token" || diagnostic.starts_with("Expected `") => {
            let token = source.get(token.start as usize..token.end as usize)?;
            return Some(if token.is_empty() {
                "Unexpected end of input".into()
            } else {
                format!("Unexpected token '{token}'")
            });
        }
        _ => return None,
    };
    Some(message.into())
}

impl FnGen<'_, '_, '_> {
    pub(super) fn script_global(&self, id: &IdentifierReference<'_>) -> Option<&ScriptGlobal> {
        self.m
            .dynamic_scope
            .as_ref()?
            .globals
            .get(id.name.as_str())
            .filter(|_| self.symbol(id).is_none())
    }

    fn load_script_global(&mut self, global: &ScriptGlobal) -> String {
        let slot = self.op(format!("dyn.global_ref @{}", global.slot));
        let value = self.op(format!("dyn.load {slot}"));
        self.flow
            .connect(Flow::Global(global.slot.clone()), self.value_flow(&value));
        value
    }

    pub(super) fn read_script_global(&mut self, global: &ScriptGlobal, name: &str) -> String {
        let value = self.load_script_global(global);
        if global.lexical {
            return self.check_init(&value, name, true, Some(&format!("{name} is not defined")));
        }
        value
    }

    pub(super) fn write_script_global(&mut self, global: &ScriptGlobal, name: &str, value: &str) {
        if global.lexical {
            let current = self.load_script_global(global);
            self.check_init(&current, name, true, None);
        }
        if global.konst {
            self.throw_error("TypeError", "Assignment to constant variable.");
        } else {
            self.store_global(&global.slot, value);
        }
    }

    pub(super) fn compile_dynamic_function(
        &mut self,
        intrinsic: usize,
        ast: &[Argument<'_>],
        args: &[String],
        span: Span,
    ) -> Result<String> {
        if ast.is_empty() {
            return Ok(self.native_intrinsic_call(intrinsic, args));
        }
        let mut strings = Vec::with_capacity(ast.len());
        for arg in ast {
            let Some(units) = self.static_string(arg.to_expression(), 0) else {
                return Ok(self.native_intrinsic_call(intrinsic, args));
            };
            let text = units.map_or_else(|| Ok("undefined".into()), |s| String::from_utf16(&s));
            let Ok(text) = text else {
                return unsupported(
                    span,
                    "Function constructor source containing lone surrogates",
                );
            };
            strings.push(text);
        }
        let body = strings.pop().unwrap_or_default();
        let params = strings.join(",");
        let allocator = Allocator::default();
        let parse = |text| crate::parse_as(&allocator, text, SourceType::script());

        // Guard the grammar boundaries independently. In particular, neither
        // argument can close its enclosing production and inject another one.
        let parameters_source = function_source(&params, "");
        let body_source = function_source("", &body);
        let source = function_source(&params, &body);
        for (parameters, text, params, body) in [
            (true, parameters_source.as_str(), params.as_str(), ""),
            (false, body_source.as_str(), "", body.as_str()),
        ] {
            let parsed = parse(text);
            if parameters
                && function_expression(&parsed.program).is_some_and(|function| {
                    (function.params.span.end as usize) < HEAD.len() + params.len() + 2
                })
            {
                self.throw_error("SyntaxError", "Arg string terminates parameters early");
                return Ok(self.undefined());
            }
            if let Some(diagnostic) = parsed.diagnostics.first() {
                let token = diagnostic.labels.first().map_or(Span::default(), |label| {
                    Span::new(label.offset(), label.offset() + label.len())
                });
                let context = if parameters {
                    SyntaxContext::Parameters
                } else {
                    SyntaxContext::Body
                };
                return self.dynamic_syntax_error(
                    &diagnostic.to_string(),
                    text,
                    token,
                    context,
                    span,
                );
            }
            if parsed.fatal_error || !parts_are_delimited(&parsed.program, params, body) {
                if parameters {
                    self.throw_error("SyntaxError", "Arg string terminates parameters early");
                    return Ok(self.undefined());
                }
                return unsupported(
                    span,
                    "Function constructor body crossing its grammar boundary",
                );
            }
        }
        let parsed = parse(&source);
        if let Some(diagnostic) = parsed.diagnostics.first() {
            let token = diagnostic.labels.first().map_or(Span::default(), |label| {
                Span::new(label.offset(), label.offset() + label.len())
            });
            return self.dynamic_syntax_error(
                &diagnostic.to_string(),
                &source,
                token,
                SyntaxContext::Body,
                span,
            );
        }
        let Some(function) = function_expression(&parsed.program) else {
            return unsupported(span, "Function constructor combined grammar");
        };
        let semantic = crate::analyze(&parsed);
        if let Some(diagnostic) = semantic.diagnostics.first() {
            let token = diagnostic.labels.first().map_or(Span::default(), |label| {
                Span::new(label.offset(), label.offset() + label.len())
            });
            let context = if diagnostic.labels.len() == 2
                && diagnostic.labels.iter().all(|label| {
                    (function.params.span.start..function.params.span.end).contains(&label.offset())
                }) {
                SyntaxContext::DuplicateParameter
            } else {
                SyntaxContext::Body
            };
            return self.dynamic_syntax_error(
                &diagnostic.to_string(),
                &source,
                token,
                context,
                span,
            );
        }

        let scoping = semantic.semantic.scoping();
        let legacy = annex_b::prepare(&parsed.program, scoping);
        let site = self.flow.dynamic_site.unwrap_or(span);
        let mut module = closures::analyze(&parsed.program, scoping, None, legacy.as_ref())
            .map_err(|error| CompileError {
                span: site,
                ..error
            })?;
        module.dynamic_scope = Some(self.m.dynamic_scope());
        module.script_goal = false;
        module.function_base = self.flow.add_functions(module.arities());
        for info in module.fns.iter_mut().skip(1) {
            info.symbol = format!("tsjs_dynamic.{}.{}", module.function_base, info.symbol);
        }

        let previous_site = self.flow.dynamic_site.replace(site);
        let emitted = (1..module.fns.len()).try_for_each(|idx| {
            let ir = module.emit_fn(idx, &parsed.program, self.flow, true)?;
            self.flow.dynamic_functions.push_str(&ir);
            Ok::<_, CompileError>(())
        });
        self.flow.dynamic_site = previous_site;
        emitted.map_err(|error| CompileError {
            span: site,
            ..error
        })?;

        let target = module.closures.expressions[&function.span.start];
        let symbol = &module.fns[target].symbol;
        let name = mlir_str(b"anonymous");
        // The runtime name and source text are observable. The synthetic
        // name is absent from the AST so it creates no inner binding.
        let display_source = format!("function anonymous({params}{BODY}{body}\n}}");
        let display_source = mlir_str(display_source.as_bytes());
        let arity = module.fns[target].length();
        let value = self.op(format!(
            "dyn.closure @{symbol}.entry, {name}, {display_source}, {arity}, true () : () -> !dyn.value"
        ));
        self.flow.seed(
            self.value_flow(&value),
            Fact::Function(module.function_base + target),
        );
        Ok(value)
    }

    fn dynamic_syntax_error(
        &mut self,
        diagnostic: &str,
        source: &str,
        token: Span,
        context: SyntaxContext,
        span: Span,
    ) -> Result<String> {
        let Some(message) = syntax_message(diagnostic, source, token, context) else {
            return unsupported(
                span,
                &format!("Function constructor syntax diagnostic: {diagnostic}"),
            );
        };
        self.throw_error("SyntaxError", &message);
        Ok(self.undefined())
    }
    pub(super) fn static_string(
        &self,
        expression: &Expression<'_>,
        depth: usize,
    ) -> Option<Option<Vec<u16>>> {
        // This also bounds work for circular constant references.
        if depth == 64 {
            return None;
        }
        match unwrap(expression) {
            Expression::StringLiteral(string) => Some(Some(string.value.encode_utf16().collect())),
            Expression::TemplateLiteral(template) => {
                let mut result = Vec::new();
                for (i, quasi) in template.quasis.iter().enumerate() {
                    result.extend(quasi.value.cooked.as_ref()?.encode_utf16());
                    if let Some(expr) = template.expressions.get(i) {
                        if let Some(text) = self.static_string(expr, depth + 1)? {
                            result.extend(text);
                        } else {
                            result.extend("undefined".encode_utf16());
                        }
                    }
                }
                Some(Some(result))
            }
            Expression::Identifier(id) => {
                let Some(binding) = self.symbol(id) else {
                    return (id.name == "undefined").then_some(None);
                };
                let initializer = self.m.constant_initializers.get(&binding)?;
                self.static_string(initializer, depth + 1)
            }
            Expression::UnaryExpression(unary) if unary.operator == UnaryOperator::Void => {
                Some(None)
            }
            Expression::BinaryExpression(binary) if binary.operator == BinaryOperator::Addition => {
                let lhs = self.static_string(&binary.left, depth + 1)?;
                let rhs = self.static_string(&binary.right, depth + 1)?;
                match (lhs, rhs) {
                    (Some(mut lhs), Some(rhs)) => {
                        lhs.extend(rhs);
                        Some(Some(lhs))
                    }
                    (None, Some(rhs)) => {
                        Some(Some("undefined".encode_utf16().chain(rhs).collect()))
                    }
                    (Some(mut lhs), None) => {
                        lhs.extend("undefined".encode_utf16());
                        Some(Some(lhs))
                    }
                    (None, None) => None,
                }
            }
            _ => None,
        }
    }
}
