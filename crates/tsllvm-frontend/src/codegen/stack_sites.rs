//! Logical source sites for calls that may be observed by stack capture.

use super::*;
use oxc_ast_visit::{Visit, walk};

pub(super) fn may_observe(program: &Program<'_>) -> bool {
    let mut scan = StackObservation(false);
    scan.visit_program(program);
    scan.0
}

struct StackObservation(bool);

impl<'a> Visit<'a> for StackObservation {
    fn visit_expression(&mut self, expression: &Expression<'a>) {
        if !self.0 {
            walk::walk_expression(self, expression);
        }
    }

    fn visit_identifier_name(&mut self, name: &IdentifierName<'a>) {
        self.0 |= stack_observation_key(name.name.as_str());
    }

    fn visit_identifier_reference(&mut self, name: &IdentifierReference<'a>) {
        self.0 |= name.name.as_str() == "Reflect";
    }

    fn visit_string_literal(&mut self, literal: &StringLiteral<'a>) {
        self.0 |= literal.value.as_str().is_some_and(stack_observation_key);
    }

    fn visit_computed_member_expression(&mut self, member: &ComputedMemberExpression<'a>) {
        match unwrap(&member.expression) {
            Expression::StringLiteral(_) | Expression::NumericLiteral(_) => {
                walk::walk_computed_member_expression(self, member);
            }
            _ => self.0 = true,
        }
    }

    fn visit_binary_expression(&mut self, binary: &BinaryExpression<'a>) {
        self.0 |= binary.operator == BinaryOperator::In
            && !matches!(unwrap(&binary.left), Expression::StringLiteral(_));
        if !self.0 {
            walk::walk_binary_expression(self, binary);
        }
    }
}

fn stack_observation_key(key: &str) -> bool {
    matches!(
        key,
        "captureStackTrace"
            | "stack"
            | "getOwnPropertyDescriptor"
            | "getOwnPropertyNames"
            | "getOwnPropertyDescriptors"
            | "hasOwn"
            | "hasOwnProperty"
            | "propertyIsEnumerable"
            | "ownKeys"
    )
}

impl FnGen<'_, '_, '_> {
    pub(super) fn scoped_call(
        &mut self,
        text: String,
        callee: &Expression<'_>,
        span: Span,
        construct: bool,
    ) -> String {
        // V8 associates member calls with the property token and ordinary
        // calls with the callee. Construction is located at the new token.
        let span = if construct {
            span
        } else {
            match unwrap(callee) {
                Expression::StaticMemberExpression(member) => member.property.span,
                Expression::ComputedMemberExpression(member) => member.expression.span(),
                callee => callee.span(),
            }
        };
        let Some(site) = self.stack_site(span, false) else {
            return self.op(text);
        };
        let identity = if self.stack_identity { " as %self" } else { "" };
        let frame = self.op(format!(
            "{op} {site}{identity}",
            op = crate::dyn_ops::DynOp::StackEnter
        ));
        let result = self.op(text);
        self.line(format!(
            "{op} {frame}",
            op = crate::dyn_ops::DynOp::StackLeave
        ));
        result
    }

    pub(super) fn stack_site(&mut self, span: Span, async_frame: bool) -> Option<String> {
        if !self.m.tracks_stack_sites {
            return None;
        }
        let source = self.m.locations.source_line(self.m.source, span)?;
        let location = self.m.throw_display_path.as_ref().map_or_else(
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
        let name = if self.idx == 0 && self.m.is_commonjs() {
            "Object.<anonymous>"
        } else {
            self.m.fns[self.idx].name
        };
        let name = mlir_str(name.as_bytes());
        let column = source.prefix().encode_utf16().count() + 1;
        let position = source.utf16_start + column - 1;
        let (enclosing_line, enclosing_column) = if self.idx == 0 {
            (1, 1)
        } else {
            let info = &self.m.fns[self.idx];
            let span = info.method_source.unwrap_or_else(|| info.node.span());
            self.m
                .locations
                .source_line(self.m.source, span)
                .map_or((1, 1), |line| {
                    (line.number, line.prefix().encode_utf16().count() + 1)
                })
        };
        let async_attr = if async_frame { ", async_frame" } else { "" };
        Some(self.op(format!(
            "{op} {name}, loc({location}) {{utf16_column = {column} : i32, \
             utf16_position = {position} : i32, enclosing_line = {enclosing_line} : i32, \
             enclosing_column = {enclosing_column} : i32{async_attr}}}",
            op = crate::dyn_ops::DynOp::StackSite
        )))
    }
}
