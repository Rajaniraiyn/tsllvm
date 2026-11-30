//! Ahead-of-time compilation of source passed to CreateDynamicFunction.
use oxc_allocator::Allocator;
use oxc_ast_visit::{Visit, walk};
use oxc_span::SourceType;

use super::*;
use crate::intrinsic_registry::{global_constructor, internal_intrinsic};
use source_arguments::StaticArgument;

#[derive(Clone)]
pub(super) struct ScriptGlobal {
    pub(super) slot: String,
    pub(super) konst: bool,
}

#[derive(Clone, Default)]
pub(super) struct DynamicScope {
    pub(super) globals: HashMap<String, ScriptGlobal>,
}

impl Module<'_, '_> {
    pub(super) fn exposes_script_bindings(&self) -> bool {
        self.script_goal
            && (self.has_dynamic_constructor || self.has_eval || self.test262_script_globals)
    }

    // Dynamic Function bodies can observe Script declarations that would
    // otherwise only need direct entries, and can call host async APIs.
    pub(super) fn detects_dynamic_constructor(&self, program: &Program<'_>) -> bool {
        struct Calls<'m, 'a, 's> {
            module: &'m Module<'a, 's>,
            found: bool,
        }

        impl<'a> Visit<'a> for Calls<'_, '_, '_> {
            fn visit_call_expression(&mut self, call: &CallExpression<'a>) {
                if self
                    .module
                    .dynamic_constructor_kind(&call.callee, 0)
                    .is_some()
                    || dynamic_calls::forwarder(&call.callee).is_some_and(|(target, _)| {
                        self.module.dynamic_constructor_kind(target, 0).is_some()
                    })
                    || (member_key(&call.callee).is_some_and(|(owner, name)| {
                        name == "apply" && self.module.unbound_name(owner) == Some("Reflect")
                    }) && call
                        .arguments
                        .first()
                        .and_then(Argument::as_expression)
                        .is_some_and(|target| {
                            self.module.dynamic_constructor_kind(target, 0).is_some()
                        }))
                {
                    self.found = true;
                } else {
                    walk::walk_call_expression(self, call);
                }
            }

            fn visit_new_expression(&mut self, new: &NewExpression<'a>) {
                if self
                    .module
                    .dynamic_constructor_kind(&new.callee, 0)
                    .is_some()
                {
                    self.found = true;
                } else {
                    walk::walk_new_expression(self, new);
                }
            }
        }

        let mut calls = Calls {
            module: self,
            found: false,
        };
        calls.visit_program(program);
        calls.found
    }

    pub(super) fn unbound_name<'id>(&self, expression: &'id Expression<'_>) -> Option<&'id str> {
        match unwrap(expression) {
            Expression::Identifier(id)
                if self.symbol(id).is_none()
                    && self
                        .dynamic_scope
                        .as_ref()
                        .is_none_or(|scope| !scope.globals.contains_key(id.name.as_str())) =>
            {
                Some(id.name.as_str())
            }
            _ => None,
        }
    }

    // Provenance selects the grammar to compile. The captured callee identity
    // still decides whether to execute the compiled closure or dispatch normally.
    pub(super) fn dynamic_constructor_kind(
        &self,
        callee: &Expression<'_>,
        depth: usize,
    ) -> Option<FunctionKind> {
        if depth >= 64 {
            return None;
        }
        if let Expression::SequenceExpression(sequence) = unwrap(callee) {
            return self.dynamic_constructor_kind(sequence.expressions.last()?, depth + 1);
        }
        if let Expression::Identifier(id) = unwrap(callee) {
            if let Some(symbol) = self.symbol(id) {
                return self.constructor_binding_candidate(symbol, depth);
            }
            return (self.unbound_name(callee) == Some("Function"))
                .then_some(FunctionKind::Ordinary);
        }
        let (base, property) = member_key(callee)?;
        self.constructor_property(base, property, depth)
    }

    pub(super) fn constructor_binding_candidate(
        &self,
        symbol: SymbolId,
        depth: usize,
    ) -> Option<FunctionKind> {
        if let Some(dynamic_calls::Candidate::Constructor(kind)) = self.dynamic_sources.get(&symbol)
        {
            return Some(*kind);
        }
        match self.initializers.get(&symbol)? {
            dynamic_calls::Initializer::Expression(expression)
            | dynamic_calls::Initializer::IteratorElement(expression) => {
                self.dynamic_constructor_kind(expression, depth + 1)
            }
            dynamic_calls::Initializer::Property(base, property) => {
                self.constructor_property(base, property, depth + 1)
            }
        }
    }

    fn constructor_property(
        &self,
        base: &Expression<'_>,
        property: &str,
        depth: usize,
    ) -> Option<FunctionKind> {
        if property == "Function"
            && matches!(self.unbound_name(base), Some("globalThis" | "global"))
        {
            return Some(FunctionKind::Ordinary);
        }
        if let Some(initializer) = self.object_property_initializer(base, property, depth) {
            return self.dynamic_constructor_kind(initializer, depth + 1);
        }
        if property != "constructor" {
            return None;
        }
        if let Some((owner, "prototype")) = member_key(base)
            && self.unbound_name(owner) == Some("Function")
        {
            return Some(FunctionKind::Ordinary);
        }
        if let Expression::CallExpression(call) = unwrap(base)
            && !call.optional
            && let Some((owner, "getPrototypeOf")) = member_key(&call.callee)
            && self.unbound_name(owner) == Some("Object")
            && let [argument] = call.arguments.as_slice()
            && let Some(function) = argument.as_expression()
        {
            return self.function_kind(function, depth + 1);
        }
        self.function_kind(base, depth + 1)
    }

    fn function_kind(&self, expression: &Expression<'_>, depth: usize) -> Option<FunctionKind> {
        if depth >= 64 {
            return None;
        }
        let node = match unwrap(expression) {
            Expression::FunctionExpression(f) => FunctionNode::Ordinary(f),
            Expression::ArrowFunctionExpression(f) => FunctionNode::Arrow(f),
            Expression::Identifier(id) => {
                let symbol = self.symbol(id)?;
                if let Some(initializer) = self
                    .initializers
                    .get(&symbol)
                    .and_then(dynamic_calls::Initializer::candidate_expression)
                {
                    return self.function_kind(initializer, depth + 1);
                }
                self.fns[*self.closures.declarations.get(&symbol)?].node
            }
            _ => return None,
        };
        match node {
            FunctionNode::Ordinary(f) => Some(FunctionKind::from_flags(f.generator, f.r#async)),
            FunctionNode::Arrow(f) => Some(FunctionKind::from_flags(false, f.r#async)),
            _ => None,
        }
    }

    pub(super) fn dynamic_scope(&self) -> DynamicScope {
        self.dynamic_scope.clone().unwrap_or_else(|| {
            let mut scope = DynamicScope::default();
            if self.script_goal && !self.host_script() {
                for (&id, binding) in &self.bindings {
                    if let Binding::Global {
                        name,
                        lexical: true,
                        konst,
                        ..
                    } = binding
                    {
                        scope.globals.insert(
                            self.scoping.symbol_name(id).into(),
                            ScriptGlobal {
                                slot: name.clone(),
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

#[derive(Clone, Copy, PartialEq, Eq)]
pub(super) enum FunctionKind {
    Ordinary,
    Generator,
    Async,
    AsyncGenerator,
}

impl FunctionKind {
    fn from_flags(generator: bool, asynchronous: bool) -> Self {
        match (generator, asynchronous) {
            (false, false) => Self::Ordinary,
            (true, false) => Self::Generator,
            (false, true) => Self::Async,
            (true, true) => Self::AsyncGenerator,
        }
    }

    fn prefix(self) -> &'static str {
        match self {
            Self::Ordinary => "function",
            Self::Generator => "function*",
            Self::Async => "async function",
            Self::AsyncGenerator => "async function*",
        }
    }

    pub(super) fn matches_callee(self, g: &mut FnGen<'_, '_, '_>, callee: &str) -> String {
        let intrinsic = match self {
            Self::Ordinary => {
                let id = global_constructor("Function").unwrap().id;
                let original = g.op(format!("dyn.intrinsic.value {id}"));
                return g.binary("seq", callee, &original);
            }
            Self::Generator => "is_generator_function_constructor",
            Self::Async => "is_async_function_constructor",
            Self::AsyncGenerator => "is_async_generator_function_constructor",
        };
        g.native_intrinsic_call(internal_intrinsic(intrinsic), &[callee.to_owned()])
    }
}

pub(super) fn member_key<'a>(
    expression: &'a Expression<'_>,
) -> Option<(&'a Expression<'a>, &'a str)> {
    match unwrap(expression) {
        Expression::StaticMemberExpression(member) if !member.optional => {
            Some((&member.object, member.property.name.as_str()))
        }
        Expression::ComputedMemberExpression(member) if !member.optional => {
            let Expression::StringLiteral(key) = unwrap(&member.expression) else {
                return None;
            };
            Some((&member.object, key.value.as_str()?))
        }
        _ => None,
    }
}
const BODY: &str = "\n) {\n";

fn function_source(head: &str, params: &str, body: &str) -> String {
    format!("{head}{params}{BODY}{body}\n}})")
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

fn parts_are_delimited(program: &Program<'_>, head: &str, params: &str, body: &str) -> bool {
    function_expression(program).is_some_and(|f| {
        let body_start = head.len() + params.len() + BODY.len() - 2;
        f.params.span.end as usize == head.len() + params.len() + 2
            && f.body.as_ref().is_some_and(|b| {
                b.span.start as usize == body_start
                    && b.span.end as usize == body_start + body.len() + 4
            })
    })
}

#[derive(Clone, Copy, PartialEq, Eq)]
pub(super) enum SyntaxContext {
    Parameters,
    Body,
    DuplicateParameter,
    Eval,
}

fn adjacent_token(text: &str) -> Option<String> {
    let text = text.trim_start();
    let first = text.chars().next()?;
    if first.is_ascii_digit() {
        return Some("Unexpected number".into());
    }
    if matches!(first, '\'' | '"') {
        return Some("Unexpected string".into());
    }
    let end = text
        .find(|c: char| !c.is_ascii_alphanumeric() && !matches!(c, '$' | '_'))
        .unwrap_or(text.len());
    let word = &text[..end];
    if word.is_empty() {
        return None;
    }
    let code = format!("'use strict'; let {word};");
    let arena = Allocator::default();
    let parsed = crate::parse_as(&arena, &code, SourceType::script());
    let identifier =
        parsed.diagnostics.is_empty() && crate::analyze(&parsed).diagnostics.is_empty();
    Some(if identifier {
        format!("Unexpected identifier '{word}'")
    } else {
        format!("Unexpected token '{word}'")
    })
}

// Translate diagnostics whose wording is observable through SyntaxError.message.
pub(super) fn syntax_message(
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
    if context == SyntaxContext::Eval
        && let Some(name) = diagnostic
            .strip_prefix("Private identifier '")
            .and_then(|message| message.strip_suffix("' is not allowed outside class bodies"))
    {
        return Some(format!(
            "Private field '{name}' must be declared in an enclosing class"
        ));
    }
    if diagnostic.starts_with("Private field '#")
        && diagnostic.ends_with("' must be declared in an enclosing class")
    {
        return Some(diagnostic.into());
    }
    let spelling = source.get(token.start as usize..token.end as usize)?;
    let message = match diagnostic {
        "Illegal 'use strict' directive in function with non-simple parameter list"
        | "Missing initializer in const declaration"
        | "Illegal break statement"
        | "Illegal continue statement: no surrounding iteration statement"
        | "Illegal newline after throw"
        | "Cannot use import statement outside a module"
        | "Delete of an unqualified identifier in strict mode." => diagnostic,
        "Use of undefined label" => return Some(format!("Undefined label '{spelling}'")),
        "Expected a semicolon or an implicit semicolon after a statement, but found none" => {
            return adjacent_token(source.get(token.end as usize..)?);
        }
        "A 'yield' expression is only allowed in a generator body."
            if context == SyntaxContext::Eval =>
        {
            return adjacent_token(source.get(token.end as usize..)?);
        }
        "Expected function name" => "Function statements require a function name",
        "Cannot use export statement outside a module" => "Unexpected token 'export'",
        "Unexpected import.meta expression" => "Cannot use 'import.meta' outside a module",
        "Cannot assign to 'arguments' in strict mode"
        | "Cannot assign to 'eval' in strict mode" => "Unexpected eval or arguments in strict mode",
        "'0'-prefixed octal literals and octal escape sequences are deprecated" => {
            if spelling.starts_with('0') {
                "Octal literals are not allowed in strict mode."
            } else {
                "Octal escape sequences are not allowed in strict mode."
            }
        }
        "`await` is only allowed within async functions and at the top levels of modules" => {
            "await is only valid in async functions and the top level bodies of modules"
        }
        "A rest parameter must be last in a parameter list" => {
            "Rest parameter must be last formal parameter"
        }
        "A rest parameter or binding pattern may not have a trailing comma."
            if context == SyntaxContext::Parameters =>
        {
            "Rest parameter must be last formal parameter"
        }
        "A rest parameter cannot have an initializer." => {
            "Rest parameter may not have a default initializer"
        }
        "Cannot use `yield` as an identifier in a generator context"
            if context == SyntaxContext::Parameters =>
        {
            "Unexpected identifier 'yield'"
        }
        "Cannot use `await` as an identifier in an async context" => "Unexpected reserved word",
        "yield expression not allowed in formal parameter" => {
            "Yield expression not allowed in formal parameter"
        }
        "await expression not allowed in formal parameter" => {
            "Illegal await-expression in formal parameters of async function"
        }
        "'with' statements are not allowed" => "Strict mode code may not include a with statement",
        "'import statement' declaration can only be used at the top level of a module" => {
            "Cannot use import statement outside a module"
        }
        "Missing catch or finally clause" => "Missing catch or finally after try",
        "A 'return' statement can only be used within a function body."
            if context == SyntaxContext::Eval =>
        {
            "Illegal return statement"
        }
        "new.target is only allowed in constructors, functions, and class field initializers"
        | "Unexpected new.target expression"
            if context == SyntaxContext::Eval =>
        {
            "new.target expression is not allowed here"
        }
        "Unterminated multiline comment" if context == SyntaxContext::Parameters => {
            "Arg string terminates parameters early"
        }
        "Unterminated string"
        | "Unterminated multiline comment"
        | "Invalid characters after number"
        | "Invalid Unicode escape sequence" => "Invalid or unexpected token",
        _ if diagnostic.starts_with("Unexpected flag ")
            && diagnostic.ends_with(" in regular expression literal") =>
        {
            "Invalid regular expression flags"
        }
        _ if diagnostic.starts_with("Invalid Character `") => "Invalid or unexpected token",
        _ if context == SyntaxContext::Parameters
            && diagnostic.starts_with("Identifier expected. '")
            && diagnostic.ends_with("' is a reserved word that cannot be used here.") =>
        {
            return Some(if spelling == "enum" {
                "Unexpected reserved word".into()
            } else {
                format!("Unexpected token '{spelling}'")
            });
        }
        _ if context == SyntaxContext::Parameters
            && (diagnostic.starts_with("Expected `)`")
                || diagnostic.starts_with("Expected `,` or `)`")
                || diagnostic.starts_with("Expected `{`")) =>
        {
            // In the parameter-only parse the synthetic `)` is immediately
            // followed by `{`. An unexpected token at that brace check means
            // the parser already consumed a closing paren inside the argument.
            "Arg string terminates parameters early"
        }
        "Unexpected token" if context == SyntaxContext::Parameters => match spelling.as_bytes() {
            [] => "Unexpected end of input",
            [b'0'..=b'9', ..] => "Unexpected number",
            [b'.', b'0'..=b'9', ..] => "Unexpected number",
            [b'\'' | b'"', ..] => "Unexpected string",
            _ => return Some(format!("Unexpected token '{spelling}'")),
        },
        _ if diagnostic.starts_with("Expected `")
            && diagnostic.ends_with("but found `Identifier`") =>
        {
            return Some(format!("Unexpected identifier '{spelling}'"));
        }
        _ if diagnostic == "Unexpected token" || diagnostic.starts_with("Expected `") => {
            return Some(if spelling.is_empty() {
                "Unexpected end of input".into()
            } else {
                format!("Unexpected token '{spelling}'")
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
        self.check_init(&value, name, true, Some(&format!("{name} is not defined")))
    }

    pub(super) fn write_script_global(&mut self, global: &ScriptGlobal, name: &str, value: &str) {
        let current = self.load_script_global(global);
        self.check_init(&current, name, true, None);
        if global.konst {
            self.throw_error("TypeError", "Assignment to constant variable.");
        } else {
            self.store_global(&global.slot, value);
        }
    }

    pub(super) fn compile_function_constructor(
        &mut self,
        intrinsic: usize,
        ast: &[Argument<'_>],
        args: &[String],
        span: Span,
    ) -> Result<String> {
        let Some(values) = self.m.static_argument_values(ast, None) else {
            return Ok(self.native_intrinsic_call(intrinsic, args));
        };
        let Some((params, body)) = self.constructor_parts(&values, span)? else {
            return Ok(self.native_intrinsic_call(intrinsic, args));
        };
        if let Some(same) = self.matches_static_values(&values, args) {
            self.guarded_value(
                &same,
                |g| g.compile_dynamic_function(FunctionKind::Ordinary, &params, &body, span),
                |g| Ok(g.native_intrinsic_call(intrinsic, args)),
            )
        } else {
            self.compile_dynamic_function(FunctionKind::Ordinary, &params, &body, span)
        }
    }

    pub(super) fn constructor_parts(
        &self,
        values: &[StaticArgument],
        span: Span,
    ) -> Result<Option<(String, String)>> {
        let mut strings = Vec::with_capacity(values.len());
        for value in values {
            let Some(text) = value.source_text() else {
                return unsupported(
                    span,
                    "Function constructor source containing lone surrogates",
                );
            };
            strings.push(text);
        }
        Ok(strings.pop().map(|body| (strings.join(","), body)))
    }

    pub(super) fn call_dynamic_alias(
        &mut self,
        callee: &Expression<'_>,
        value: &str,
        receiver: Option<&str>,
        ast: &[Argument<'_>],
        args: &[String],
        span: Span,
    ) -> Result<Option<String>> {
        if args.is_empty() {
            return Ok(None);
        }
        let Some(kind) = self.m.dynamic_constructor_kind(callee, 0) else {
            return Ok(None);
        };
        let Some(values) = self.m.static_argument_values(ast, None) else {
            return Ok(None);
        };
        let Some((params, body)) = self.constructor_parts(&values, span)? else {
            return Ok(None);
        };
        let same = kind.matches_callee(self, value);
        let same = self.truthy(&same);
        let same = self.guard_static_values(same, &values, args);
        self.guarded_value(
            &same,
            |g| g.compile_dynamic_function(kind, &params, &body, span),
            |g| {
                let label = g.callee_label(callee);
                let operands = args.join(", ");
                let result = if let Some(receiver) = receiver {
                    g.op(format!(
                        "dyn.invoke {value}, {receiver}({operands}) {label}"
                    ))
                } else {
                    let result = g.op(format!("dyn.construct {value}({operands}) {label}"));
                    g.flow.new_object(g.value_flow(&result));
                    g.flow
                        .seed_builtin_exception(g.body_id, g.handlers.last().cloned());
                    result
                };
                g.check_call(&result, None, value, args, span);
                Ok(result)
            },
        )
        .map(Some)
    }

    pub(super) fn compile_dynamic_function(
        &mut self,
        kind: FunctionKind,
        params: &str,
        body: &str,
        span: Span,
    ) -> Result<String> {
        let prefix = kind.prefix();
        let head = format!("({prefix}(");
        let allocator = Allocator::default();
        let parse = |text| crate::parse_as(&allocator, text, SourceType::script());

        // Guard the grammar boundaries independently. In particular, neither
        // argument can close its enclosing production and inject another one.
        let parameters_source = function_source(&head, params, "");
        let body_source = function_source(&head, "", body);
        let source = function_source(&head, params, body);
        for (parameters, text, params, body) in [
            (true, parameters_source.as_str(), params, ""),
            (false, body_source.as_str(), "", body),
        ] {
            let parsed = parse(text);
            if parameters
                && function_expression(&parsed.program).is_some_and(|function| {
                    (function.params.span.end as usize) < head.len() + params.len() + 2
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
            if parsed.fatal_error || !parts_are_delimited(&parsed.program, &head, params, body) {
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
        let info = &module.fns[target];
        // The synthetic name is absent from the AST so it creates no inner binding.
        let display_source = format!("{prefix} anonymous({params}{BODY}{body}\n}}");
        let spec = format!(
            "@{}.entry, \"anonymous\", {}, {}, {} () : () -> !dyn.value",
            info.symbol,
            mlir_str(display_source.as_bytes()),
            info.length(),
            kind == FunctionKind::Ordinary,
        );
        Ok(self.emit_closure(info, module.function_base + target, &spec))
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
        self.m.static_source_string(expression, depth)
    }
}

impl Module<'_, '_> {
    pub(super) fn static_argument_values<'a>(
        &'a self,
        arguments: &'a [Argument<'a>],
        limit: Option<usize>,
    ) -> Option<Vec<StaticArgument>> {
        infer_argument_values(arguments, limit, &|id| self.source_initializer(id, true))
    }

    pub(super) fn static_array_values<'a>(
        &'a self,
        expression: &'a Expression<'a>,
        values: &mut Vec<StaticArgument>,
        limit: Option<usize>,
        depth: usize,
    ) -> Option<()> {
        infer_array_values(expression, values, limit, depth, &|id| {
            self.source_initializer(id, true)
        })
    }

    pub(super) fn static_source_string(
        &self,
        expression: &Expression<'_>,
        depth: usize,
    ) -> Option<Option<Vec<u16>>> {
        self.infer_string(expression, depth, false)
    }

    pub(super) fn string_candidate(
        &self,
        expression: &Expression<'_>,
        depth: usize,
    ) -> Option<Option<Vec<u16>>> {
        self.infer_string(expression, depth, true)
    }

    pub(super) fn binding_source_candidate(&self, symbol: SymbolId) -> Option<Vec<u16>> {
        if let Some(dynamic_calls::Candidate::String(units)) = self.dynamic_sources.get(&symbol) {
            return Some(units.clone());
        }
        self.string_candidate(self.initializers.get(&symbol)?.expression()?, 0)?
    }

    fn infer_string<'a>(
        &'a self,
        expression: &'a Expression<'a>,
        depth: usize,
        allow_initializers: bool,
    ) -> Option<Option<Vec<u16>>> {
        infer_string(expression, depth, &|id| {
            self.source_initializer(id, allow_initializers)
        })
    }

    fn source_initializer<'a>(
        &'a self,
        id: &IdentifierReference<'a>,
        allow_initializers: bool,
    ) -> Option<SourceCandidate<'a>> {
        let Some(binding) = self.symbol(id) else {
            return (id.name == "undefined").then_some(SourceCandidate::Undefined);
        };
        let initializer = if allow_initializers {
            if let Some(dynamic_calls::Candidate::String(source)) =
                self.dynamic_sources.get(&binding)
            {
                return Some(SourceCandidate::String(source.clone()));
            }
            self.initializers.get(&binding)?.expression()?
        } else {
            self.constant_initializer(binding)?
        };
        Some(SourceCandidate::Expression(initializer))
    }
}

pub(super) enum SourceCandidate<'a> {
    Expression(&'a Expression<'a>),
    String(Vec<u16>),
    Undefined,
}

pub(super) fn infer_argument_values<'a>(
    arguments: &'a [Argument<'a>],
    limit: Option<usize>,
    resolve: &impl Fn(&IdentifierReference<'a>) -> Option<SourceCandidate<'a>>,
) -> Option<Vec<StaticArgument>> {
    let mut values = Vec::new();
    for argument in arguments {
        if let Argument::SpreadElement(spread) = argument {
            infer_array_values(&spread.argument, &mut values, limit, 0, resolve)?;
        } else {
            values.push(StaticArgument::infer(argument.to_expression(), 0, resolve)?);
        }
        if limit == Some(values.len()) {
            break;
        }
    }
    Some(values)
}

fn infer_array_values<'a>(
    expression: &'a Expression<'a>,
    values: &mut Vec<StaticArgument>,
    limit: Option<usize>,
    depth: usize,
    resolve: &impl Fn(&IdentifierReference<'a>) -> Option<SourceCandidate<'a>>,
) -> Option<()> {
    if depth >= 64 || values.len() >= 128 {
        return None;
    }
    match unwrap(expression) {
        Expression::SequenceExpression(sequence) => {
            infer_array_values(
                sequence.expressions.last()?,
                values,
                limit,
                depth + 1,
                resolve,
            )?;
        }
        Expression::ArrayExpression(array) => {
            for element in &array.elements {
                match element {
                    ArrayExpressionElement::Elision(_) => values.push(StaticArgument::Undefined),
                    ArrayExpressionElement::SpreadElement(spread) => {
                        infer_array_values(&spread.argument, values, limit, depth + 1, resolve)?;
                    }
                    item => values.push(StaticArgument::infer(item.to_expression(), 0, resolve)?),
                }
                if limit == Some(values.len()) {
                    break;
                }
            }
        }
        Expression::Identifier(id) => {
            let SourceCandidate::Expression(initializer) = resolve(id)? else {
                return None;
            };
            infer_array_values(initializer, values, limit, depth + 1, resolve)?;
        }
        _ => return None,
    }
    Some(())
}

pub(super) fn infer_string<'a>(
    expression: &'a Expression<'a>,
    depth: usize,
    resolve: &impl Fn(&IdentifierReference<'a>) -> Option<SourceCandidate<'a>>,
) -> Option<Option<Vec<u16>>> {
    // This also bounds work for circular constant references.
    if depth >= 64 {
        return None;
    }
    match unwrap(expression) {
        Expression::SequenceExpression(sequence) => {
            infer_string(sequence.expressions.last()?, depth + 1, resolve)
        }
        Expression::StringLiteral(string) => Some(Some(string.value.encode_utf16().collect())),
        Expression::TemplateLiteral(template) => {
            let mut result = Vec::new();
            for (i, quasi) in template.quasis.iter().enumerate() {
                result.extend(quasi.value.cooked.as_ref()?.encode_utf16());
                if let Some(expr) = template.expressions.get(i) {
                    let (_, text) = concat_operand(expr, depth + 1, resolve)?;
                    result.extend(text);
                }
            }
            Some(Some(result))
        }
        Expression::Identifier(id) => match resolve(id)? {
            SourceCandidate::Expression(init) => infer_string(init, depth + 1, resolve),
            SourceCandidate::String(units) => Some(Some(units)),
            SourceCandidate::Undefined => Some(None),
        },
        Expression::UnaryExpression(unary) if unary.operator == UnaryOperator::Void => Some(None),
        Expression::BinaryExpression(binary) if binary.operator == BinaryOperator::Addition => {
            let (left_string, mut left) = concat_operand(&binary.left, depth + 1, resolve)?;
            let (right_string, right) = concat_operand(&binary.right, depth + 1, resolve)?;
            if !left_string && !right_string {
                return None;
            }
            left.extend(right);
            Some(Some(left))
        }
        _ => None,
    }
}

fn concat_operand<'a>(
    expression: &'a Expression<'a>,
    depth: usize,
    resolve: &impl Fn(&IdentifierReference<'a>) -> Option<SourceCandidate<'a>>,
) -> Option<(bool, Vec<u16>)> {
    if let Some(value) = infer_string(expression, depth, resolve) {
        return Some(match value {
            Some(text) => (true, text),
            None => (false, "undefined".encode_utf16().collect()),
        });
    }
    // Rust and ECMAScript use the same decimal spelling for safe integers.
    let text = match unwrap(expression) {
        Expression::NumericLiteral(number)
            if number.value.fract() == 0.0 && number.value.abs() < 9_007_199_254_740_992.0 =>
        {
            return Some((
                false,
                (number.value as i64).to_string().encode_utf16().collect(),
            ));
        }
        Expression::BooleanLiteral(boolean) => {
            if boolean.value {
                "true"
            } else {
                "false"
            }
        }
        Expression::NullLiteral(_) => "null",
        _ => return None,
    };
    Some((false, text.encode_utf16().collect()))
}
