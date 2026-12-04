//! Logical source sites for calls that may be observed by stack capture.

use super::*;
use crate::diagnostics::{LineIndex, SourceLine};
use oxc_ast_visit::{Visit, walk};
use oxc_syntax::keyword::is_reserved_keyword;
use oxc_syntax::scope::ScopeFlags;

pub(super) fn may_observe(program: &Program<'_>) -> bool {
    let mut scan = StackObservation::default();
    scan.visit_program(program);
    scan.observed
}

#[derive(Default)]
struct StackObservation {
    observed: bool,
    caught: bool,
}

impl<'a> Visit<'a> for StackObservation {
    fn visit_expression(&mut self, expression: &Expression<'a>) {
        if !self.observed {
            walk::walk_expression(self, expression);
        }
    }

    fn visit_identifier_name(&mut self, name: &IdentifierName<'a>) {
        self.observed |= stack_observation_key(name.name.as_str());
    }

    fn visit_identifier_reference(&mut self, name: &IdentifierReference<'a>) {
        self.observed |= matches!(name.name.as_str(), "Reflect" | "eval");
    }

    fn visit_string_literal(&mut self, literal: &StringLiteral<'a>) {
        self.observed |= literal.value.as_str().is_some_and(stack_observation_key);
    }

    fn visit_computed_member_expression(&mut self, member: &ComputedMemberExpression<'a>) {
        match unwrap(&member.expression) {
            Expression::StringLiteral(_) | Expression::NumericLiteral(_) => {
                walk::walk_computed_member_expression(self, member);
            }
            _ => self.observed = true,
        }
    }

    fn visit_binary_expression(&mut self, binary: &BinaryExpression<'a>) {
        self.observed |= binary.operator == BinaryOperator::In
            && !matches!(unwrap(&binary.left), Expression::StringLiteral(_));
        if !self.observed {
            walk::walk_binary_expression(self, binary);
        }
    }

    fn visit_try_statement(&mut self, statement: &TryStatement<'a>) {
        let caught = self.caught;
        self.caught |= statement.handler.is_some();
        self.visit_block_statement(&statement.block);
        self.caught = caught;
        if let Some(handler) = &statement.handler {
            self.visit_catch_clause(handler);
        }
        if let Some(finalizer) = &statement.finalizer {
            self.visit_block_statement(finalizer);
        }
    }

    fn visit_function(&mut self, function: &Function<'a>, flags: ScopeFlags) {
        let caught = std::mem::replace(&mut self.caught, false);
        walk::walk_function(self, function, flags);
        self.caught = caught;
    }

    fn visit_arrow_function_expression(&mut self, function: &ArrowFunctionExpression<'a>) {
        let caught = std::mem::replace(&mut self.caught, false);
        walk::walk_arrow_function_expression(self, function);
        self.caught = caught;
    }

    fn visit_throw_statement(&mut self, statement: &ThrowStatement<'a>) {
        self.observed |= !self.caught
            && !matches!(
                unwrap(&statement.argument),
                Expression::NullLiteral(_)
                    | Expression::BooleanLiteral(_)
                    | Expression::NumericLiteral(_)
                    | Expression::StringLiteral(_)
                    | Expression::BigIntLiteral(_)
            );
        self.visit_expression(&statement.argument);
    }
}

/// Collects the calls that HasCallInTailPosition finds in a returned
/// expression (ECMA-262 15.10.2). Optional chains and super calls are not
/// tail calls.
fn tail_calls(expression: &Expression<'_>, calls: &mut Vec<Span>) {
    match unwrap(expression) {
        Expression::CallExpression(call)
            if !call.optional && !matches!(unwrap(&call.callee), Expression::Super(_)) =>
        {
            calls.push(call.span);
        }
        Expression::TaggedTemplateExpression(tagged) => calls.push(tagged.span),
        Expression::SequenceExpression(sequence) => {
            if let Some(last) = sequence.expressions.last() {
                tail_calls(last, calls);
            }
        }
        Expression::ConditionalExpression(conditional) => {
            tail_calls(&conditional.consequent, calls);
            tail_calls(&conditional.alternate, calls);
        }
        Expression::LogicalExpression(logical) => tail_calls(&logical.right, calls),
        _ => {}
    }
}

fn stack_observation_key(key: &str) -> bool {
    matches!(
        key,
        "captureStackTrace"
            | "stack"
            | "eval"
            | "reject"
            | "getOwnPropertyDescriptor"
            | "getOwnPropertyNames"
            | "getOwnPropertyDescriptors"
            | "hasOwn"
            | "hasOwnProperty"
            | "propertyIsEnumerable"
            | "ownKeys"
    )
}

pub(super) struct EvalStackLocation {
    origin: String,
    source_url: bool,
    original_source: String,
    lines: LineIndex,
    added_bytes: usize,
}

impl EvalStackLocation {
    fn source_line(&self, span: Span) -> Option<SourceLine<'_>> {
        let offset = (span.start as usize).checked_sub(self.added_bytes)?;
        Some(self.lines.source_line(&self.original_source, offset))
    }
}

impl Module<'_, '_> {
    fn eval_stack(&self) -> Option<&EvalStackLocation> {
        self.eval_entry.as_ref()?.stack_location.as_ref()
    }

    pub(super) fn stack_source_line(&self, span: Span) -> Option<SourceLine<'_>> {
        if let Some(eval) = self.eval_stack() {
            eval.source_line(span)
        } else {
            self.locations.source_line(self.source, span)
        }
    }

    /// Whether throws carry a source site to the host's uncaught-exception
    /// report. A `finally` that saves a pending throw must keep its site too.
    pub(super) fn reports_throw_sites(&self) -> bool {
        self.fatal_excerpt_path().is_some()
    }

    pub(super) fn fatal_excerpt_path(&self) -> Option<&str> {
        if let Some(eval) = self.eval_stack() {
            Some(if eval.source_url {
                &eval.origin
            } else {
                "<anonymous_script>"
            })
        } else {
            self.throw_display_path.as_deref()
        }
    }

    /// A strict, ordinary function whose body only returns a literal, `this`,
    /// a function, or a parameter, `var` or function binding cannot throw or
    /// capture a stack, so a direct call to it needs no scope.
    pub(super) fn stack_transparent(&self, target: usize) -> bool {
        let info = &self.fns[target];
        let FunctionNode::Ordinary(function) = info.node else {
            return false;
        };
        let Some(body) = &function.body else {
            return false;
        };
        target != 0
            && self.is_strict(target)
            && !info.is_async()
            && !info.is_generator()
            && function.params.rest.is_none()
            && function.params.items.iter().all(|param| {
                param.initializer.is_none()
                    && matches!(param.pattern, BindingPattern::BindingIdentifier(_))
            })
            && body.statements.iter().all(|statement| match statement {
                Statement::ReturnStatement(ret) => ret
                    .argument
                    .as_ref()
                    .is_none_or(|value| self.transparent_value(value)),
                _ => false,
            })
    }

    fn transparent_value(&self, expression: &Expression<'_>) -> bool {
        match unwrap(expression) {
            Expression::NullLiteral(_)
            | Expression::BooleanLiteral(_)
            | Expression::NumericLiteral(_)
            | Expression::StringLiteral(_)
            | Expression::BigIntLiteral(_)
            | Expression::ThisExpression(_)
            | Expression::FunctionExpression(_)
            | Expression::ArrowFunctionExpression(_) => true,
            // These bindings are initialized on entry, so reading one never
            // throws.
            Expression::Identifier(id) => self.symbol(id).is_some_and(|symbol| {
                let flags = self.scoping.symbol_flags(symbol);
                flags.is_function() || flags.is_function_scoped_declaration()
            }),
            _ => false,
        }
    }

    /// Whether function `idx` gets a `.entry` closure wrapper: expressions
    /// always do, declarations only when some use needs the function value.
    pub(super) fn has_closure_entry(&self, idx: usize) -> bool {
        idx != 0 && (!self.fns[idx].declaration || self.closures.materialized.contains(&idx))
    }

    pub(super) fn tracks_function_identity(&self, idx: usize) -> bool {
        self.tracks_stack_sites && self.has_closure_entry(idx)
    }

    pub(super) fn records_constructor_kind(&self, idx: usize) -> bool {
        let function = &self.fns[idx];
        self.tracks_function_identity(idx)
            && matches!(function.node, FunctionNode::Ordinary(_))
            && !function.is_async()
            && !function.is_generator()
            && !self.is_direct_literal(idx)
    }

    pub(super) fn passes_new_target(&self, idx: usize) -> bool {
        idx != 0
            && !self.fns[idx].lexical_function()
            && (self.fns[idx].class.new_target || self.records_constructor_kind(idx))
    }

    fn passes_stack_receiver(&self, idx: usize) -> bool {
        self.tracks_function_identity(idx)
            && !self.fns[idx].lexical_function()
            && !self.is_direct_literal(idx)
    }

    pub(super) fn passes_receiver(&self, idx: usize) -> bool {
        self.fns[idx].takes_receiver() || self.passes_stack_receiver(idx)
    }
}

#[derive(Clone, Copy)]
pub(super) enum FrameKind {
    Ordinary,
    Constructor,
    Async,
}

fn call_open_paren(source: &str, callee: Span, call: Span) -> Option<Span> {
    let suffix = source.get(callee.end as usize..call.end as usize)?;
    let mut tail = suffix;
    loop {
        tail = tail.trim_start_matches(|c: char| c.is_whitespace() || c == '\u{feff}');
        if tail.starts_with('(') {
            let start = call.end - tail.len() as u32;
            return Some(Span::new(start, start + 1));
        }
        tail = if let Some(comment) = tail.strip_prefix("/*") {
            comment.split_once("*/")?.1
        } else if let Some(comment) = tail.strip_prefix("//") {
            &comment[comment.find(['\n', '\r', '\u{2028}', '\u{2029}'])?..]
        } else {
            tail.strip_prefix("?.")?
        };
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn eval_stack_location(
        &self,
        caller: Span,
        original_source: &str,
        program: &Program<'_>,
        added_bytes: usize,
    ) -> Option<EvalStackLocation> {
        let name = self.m.fns[self.idx].name;
        let name = if name.is_empty() { "<anonymous>" } else { name };
        let source_url = program.comments.iter().rev().find_map(|comment| {
            let text = comment.span.source_text(program.source_text);
            let rest = text
                .strip_prefix("//#")
                .or_else(|| text.strip_prefix("//@"))?;
            let url = rest.trim_start().strip_prefix("sourceURL=")?.trim();
            (!url.is_empty() && !url.contains(|c: char| c.is_whitespace() || c == '\0'))
                .then_some(url)
        });
        let origin = if let Some(url) = source_url {
            url.to_owned()
        } else if let Some(eval) = self.m.eval_stack() {
            format!("eval at {name} ({})", eval.origin)
        } else {
            let source = self.m.stack_source_line(caller)?;
            let column = source.prefix().encode_utf16().count() + 1;
            let file = self
                .m
                .throw_display_path
                .as_deref()
                .unwrap_or("<anonymous>");
            format!("eval at {name} ({file}:{}:{column})", source.number)
        };
        Some(EvalStackLocation {
            origin,
            source_url: source_url.is_some(),
            original_source: original_source.to_owned(),
            lines: LineIndex::new(original_source),
            added_bytes,
        })
    }

    /// Evaluates a returned expression. In strict code a call in tail
    /// position replaces the caller's activation (ECMA-262 15.10.3), so it
    /// publishes no logical frame: keeping one would hold the caller's frame
    /// live across the call and make tail recursion consume native stack.
    pub(super) fn returned_expr(&mut self, expression: &Expression<'_>) -> Result<String> {
        if !self.m.tracks_stack_sites || !self.in_tail_position() {
            return self.expr(expression);
        }
        let mut calls = Vec::new();
        tail_calls(expression, &mut calls);
        let outer = std::mem::replace(&mut self.tail_calls, calls);
        let result = self.expr(expression);
        self.tail_calls = outer;
        result
    }

    // IsInTailPosition: strict, not in a generator or async body, and no
    // try block, finally, iterator close or disposal runs after the call.
    // Derived constructors still validate the returned value.
    fn in_tail_position(&self) -> bool {
        let function = &self.m.fns[self.idx];
        self.idx != 0
            && self.strict()
            && !function.is_async()
            && !function.is_generator()
            && !function.class.derived
            && self.handlers.is_empty()
            && self.finalizers.is_empty()
            && self.disposal.is_none()
            && self.targets.iter().all(|target| !target.close_on_break)
    }

    pub(super) fn scoped_call(
        &mut self,
        text: String,
        callee: &Expression<'_>,
        span: Span,
        construct: bool,
    ) -> String {
        if !construct && self.tail_calls.contains(&span) {
            return self.op(text);
        }
        // V8 associates ordinary dotted calls with the identifier. For
        // computed keys and keyword tokens it uses the opening parenthesis.
        let span = if construct {
            span
        } else {
            match unwrap(callee) {
                Expression::StaticMemberExpression(member) => {
                    let name = member.property.span.source_text(self.m.source);
                    if is_reserved_keyword(name)
                        && !matches!(
                            name,
                            "await"
                                | "yield"
                                | "let"
                                | "static"
                                | "super"
                                | "implements"
                                | "interface"
                                | "package"
                                | "private"
                                | "protected"
                                | "public"
                        )
                    {
                        call_open_paren(self.m.source, callee.span(), span)
                            .unwrap_or(member.property.span)
                    } else {
                        member.property.span
                    }
                }
                Expression::ComputedMemberExpression(member) => {
                    call_open_paren(self.m.source, callee.span(), span)
                        .unwrap_or_else(|| member.expression.span())
                }
                callee => callee.span(),
            }
        };
        self.scoped_site_op(text, span)
    }

    pub(super) fn scoped_site_op(&mut self, text: String, span: Span) -> String {
        self.with_stack_site(span, |g| g.op(text))
    }

    pub(super) fn scoped_eval_call(&mut self, text: String, span: Span, indirect: bool) -> String {
        self.with_stack_site(span, |g| {
            if !indirect {
                return g.op(text);
            }
            let original = g.native_intrinsic_call(
                crate::intrinsic_registry::internal_intrinsic("eval_original"),
                &[],
            );
            let site = g.op(format!(
                r#"{stack_site} "eval", loc("<anonymous>":1:1) {{eval_builtin}}"#,
                stack_site = crate::dyn_ops::DynOp::StackSite,
            ));
            let frame = g.op(format!(
                "{stack_enter} {site} as {original}",
                stack_enter = crate::dyn_ops::DynOp::StackEnter,
            ));
            let result = g.op(text);
            g.line(format!(
                "{leave} {frame}",
                leave = crate::dyn_ops::DynOp::StackLeave
            ));
            result
        })
    }

    fn with_stack_site(&mut self, span: Span, emit: impl FnOnce(&mut Self) -> String) -> String {
        let Some(mut site) = self.stack_site(span, FrameKind::Ordinary) else {
            return emit(self);
        };
        if self.m.records_constructor_kind(self.idx) {
            let constructor = self.stack_site(span, FrameKind::Constructor).unwrap();
            let undefined = self.undefined();
            let constructing = self.binary(BinOp::StrictInequality, "%new_target", &undefined);
            let constructing = self.truthy(&constructing);
            site = self.op(format!(
                "arith.select {constructing}, {constructor}, {site} : !dyn.stack_pc"
            ));
        }
        let identity = if self.takes_self { " as %self" } else { "" };
        let receiver = if self.m.passes_stack_receiver(self.idx) {
            Some("%receiver".to_owned())
        } else if self.idx == 0 && self.m.eval_stack().is_some() && !self.strict() {
            Some(self.realm_global())
        } else {
            None
        };
        let receiver = receiver.map_or_else(String::new, |receiver| format!(" with {receiver}"));
        let frame = self.op(format!(
            "{op} {site}{identity}{receiver}",
            op = crate::dyn_ops::DynOp::StackEnter
        ));
        let result = emit(self);
        self.line(format!(
            "{op} {frame}",
            op = crate::dyn_ops::DynOp::StackLeave
        ));
        result
    }

    pub(super) fn stack_site(&mut self, span: Span, kind: FrameKind) -> Option<String> {
        if !self.m.tracks_stack_sites {
            return None;
        }
        let source = self.m.stack_source_line(span)?;
        let eval = self.m.eval_stack();
        let file = eval
            .map(|eval| eval.origin.as_str())
            .or(self.m.throw_display_path.as_deref());
        let location = file.map_or_else(
            || self.m.locations.at(span).to_string(),
            |file| {
                format!(
                    "{}:{}:{}",
                    mlir_str(file.as_bytes()),
                    source.number,
                    source.prefix().len() + 1
                )
            },
        );
        let commonjs = self.m.is_commonjs()
            || (self.m.linked.is_none() && self.m.throw_display_path.is_some());
        let function = &self.m.fns[self.idx];
        let name = if self.idx == 0 {
            if eval.is_some() {
                b"eval".as_slice()
            } else if commonjs {
                b"Object.<anonymous>".as_slice()
            } else {
                b""
            }
        } else {
            self.m
                .closures
                .accessor_names
                .get(&function.node.span().start)
                .map_or(function.name.as_bytes(), Vec::as_slice)
        };
        let name = mlir_str(name);
        let column = source.prefix().encode_utf16().count() + 1;
        let position = source.utf16_start + column - 1;
        let (enclosing_line, enclosing_column) = if self.idx == 0 {
            (1, 1)
        } else {
            let info = &self.m.fns[self.idx];
            let span = info.method_source.unwrap_or_else(|| info.node.span());
            self.m.stack_source_line(span).map_or((1, 1), |line| {
                (line.number, line.prefix().encode_utf16().count() + 1)
            })
        };
        let async_frame = matches!(kind, FrameKind::Async);
        let frame_attr = match kind {
            FrameKind::Ordinary => "",
            FrameKind::Constructor => ", constructor_frame",
            FrameKind::Async => ", async_frame",
        };
        let strict_attr = if self.m.is_strict(self.idx) {
            ", strict_frame"
        } else {
            ""
        };
        let eval_attr = match eval {
            Some(eval) if eval.source_url => ", eval_frame, eval_source_url",
            Some(_) => ", eval_frame",
            None => "",
        };
        let entry_attr = if self.idx == 0
            && !async_frame
            && self.m.linked.as_ref().is_none_or(|linked| linked.id == 0)
        {
            if commonjs {
                ", commonjs_entry"
            } else if self.m.linked.is_some() {
                ", esm_entry"
            } else {
                ""
            }
        } else {
            ""
        };
        let excerpt = self
            .m
            .fatal_excerpt_path()
            .filter(|_| !async_frame)
            .map_or_else(String::new, |path| {
                let excerpt = super::throw_sites::excerpt(path, source);
                format!(", fatal_excerpt = {}", mlir_str(excerpt.as_bytes()))
            });
        Some(self.op(format!(
            "{op} {name}, loc({location}) {{utf16_column = {column} : i32, \
             utf16_position = {position} : i32, enclosing_line = {enclosing_line} : i32, \
             enclosing_column = {enclosing_column} : i32{frame_attr}{entry_attr}{strict_attr}{eval_attr}{excerpt}}}",
            op = crate::dyn_ops::DynOp::StackSite
        )))
    }
}
