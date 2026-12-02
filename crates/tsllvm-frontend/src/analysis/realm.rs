use oxc_ast_visit::{Visit, walk};
use oxc_semantic::Scoping;
use oxc_span::Span;
use oxc_syntax::operator::UnaryOperator;
use oxc_syntax::scope::ScopeFlags;

use super::*;
use crate::intrinsic_registry::{
    Constructor, ConstructorInput, async_global, console_method, global_constructor, global_member,
    realm_namespace,
};

pub(crate) fn realm_binding(name: &str) -> bool {
    realm_namespace(name) || global_constructor(name).is_some() || async_global(name)
}

/// Global bindings a Node.js host provides that tsllvm doesn't implement yet.
/// An unresolved reference to one of these is a compile error rather than a
/// ReferenceError, because in Node it would resolve.
pub(crate) fn is_host_global(name: &str) -> bool {
    realm_binding(name)
        || node_global_type(name).is_some()
        // Intl and the CommonJS module-scope bindings aren't realm bindings.
        || matches!(
            name,
            "Intl" | "require" | "module" | "exports" | "__filename" | "__dirname"
        )
}

/// Types of globals supplied by the default Node host profile.
pub(crate) fn node_global_type(name: &str) -> Option<&'static [u8]> {
    match name {
        "Temporal" | "WebAssembly" | "performance" | "crypto" | "navigator" => Some(b"object"),
        "structuredClone"
        | "fetch"
        | "URL"
        | "TextEncoder"
        | "TextDecoder"
        | "AbortController"
        | "AbortSignal"
        | "Event"
        | "EventTarget"
        | "atob"
        | "btoa"
        | "Blob"
        | "File"
        | "FormData"
        | "Headers"
        | "Request"
        | "Response"
        | "WebSocket"
        | "BroadcastChannel"
        | "MessageChannel"
        | "MessagePort"
        | "MessageEvent"
        | "DOMException"
        | "ReadableStream"
        | "WritableStream"
        | "TransformStream"
        | "CompressionStream"
        | "DecompressionStream"
        | "CustomEvent"
        | "Navigator" => Some(b"function"),
        _ => None,
    }
}

pub(crate) fn member_path<'a, 'b>(
    call: &'b CallExpression<'a>,
    scoping: &Scoping,
) -> Option<(&'b str, &'b str)> {
    let Expression::StaticMemberExpression(member) = unwrap(&call.callee) else {
        return None;
    };
    let Expression::Identifier(object) = unwrap(&member.object) else {
        return None;
    };
    (object
        .reference_id
        .get()
        .and_then(|reference| scoping.get_reference(reference).symbol_id())
        .is_none()
        && !member.optional
        && !call.optional)
        .then_some((object.name.as_str(), member.property.name.as_str()))
}

pub(crate) fn constructor_callee<'a>(
    callee: &'a Expression<'_>,
    scoping: &Scoping,
) -> Option<(&'a str, Constructor)> {
    let Expression::Identifier(id) = unwrap(callee) else {
        return None;
    };
    if id
        .reference_id
        .get()
        .and_then(|reference| scoping.get_reference(reference).symbol_id())
        .is_some()
    {
        return None;
    }
    let name = id.name.as_str();
    global_constructor(name).map(|intrinsic| (name, intrinsic))
}

/// Unobserved console identities cannot be reached through a property store.
/// Looking up a realm binding as a value opens the realm to mutation via aliases.
pub(crate) fn observes_realm(
    program: &Program<'_>,
    scoping: &Scoping,
    is_console_require: impl Fn(Span) -> bool,
) -> bool {
    struct Observations<'s, F> {
        scoping: &'s Scoping,
        observes: bool,
        ordinary_depth: usize,
        script: bool,
        is_console_require: F,
    }
    impl<'a, F: Fn(Span) -> bool> Visit<'a> for Observations<'_, F> {
        fn visit_function(&mut self, function: &Function<'a>, flags: ScopeFlags) {
            self.ordinary_depth += 1;
            walk::walk_function(self, function, flags);
            self.ordinary_depth -= 1;
        }

        fn visit_call_expression(&mut self, call: &CallExpression<'a>) {
            if has_spread(&call.arguments) {
                self.observes = true;
            }
            let direct_console_require = matches!(unwrap(&call.callee), Expression::StaticMemberExpression(member)
                if !call.optional && !member.optional
                && console_method(member.property.name.as_str()).is_some()
                && matches!(unwrap(&member.object), Expression::CallExpression(require)
                    if (self.is_console_require)(require.span)));
            if direct_console_require
                || member_path(call, self.scoping).is_some_and(|(owner, name)| {
                    owner == "console" || global_member(owner, name).is_some()
                })
                || (!call.optional
                    && constructor_callee(&call.callee, self.scoping)
                        .is_some_and(|(_, ctor)| ctor.input != ConstructorInput::CompiledSource))
            {
                self.visit_arguments(&call.arguments);
            } else {
                self.observes |= (self.is_console_require)(call.span);
                walk::walk_call_expression(self, call);
            }
        }

        fn visit_new_expression(&mut self, new: &NewExpression<'a>) {
            if constructor_callee(&new.callee, self.scoping).is_some_and(|(_, constructor)| {
                constructor.input == ConstructorInput::CompiledMatcher
            }) {
                self.visit_arguments(&new.arguments);
            } else {
                walk::walk_new_expression(self, new);
            }
        }

        fn visit_if_statement(&mut self, statement: &IfStatement<'a>) {
            match boolean_literal(&statement.test) {
                Some(true) => self.visit_statement(&statement.consequent),
                Some(false) => {
                    if let Some(alternate) = &statement.alternate {
                        self.visit_statement(alternate);
                    }
                }
                None => walk::walk_if_statement(self, statement),
            }
        }

        fn visit_conditional_expression(&mut self, expression: &ConditionalExpression<'a>) {
            match boolean_literal(&expression.test) {
                Some(true) => self.visit_expression(&expression.consequent),
                Some(false) => self.visit_expression(&expression.alternate),
                None => walk::walk_conditional_expression(self, expression),
            }
        }

        fn visit_logical_expression(&mut self, expression: &LogicalExpression<'a>) {
            if let Some(selected) = literal_short_circuit(expression) {
                self.visit_expression(selected);
            } else {
                walk::walk_logical_expression(self, expression);
            }
        }

        fn visit_this_expression(&mut self, _: &ThisExpression) {
            self.observes |= self.script || self.ordinary_depth != 0;
        }

        fn visit_unary_expression(&mut self, expression: &UnaryExpression<'a>) {
            // A direct typeof probe does not expose the binding's value.
            if expression.operator == UnaryOperator::Typeof
                && matches!(unwrap(&expression.argument), Expression::Identifier(_))
            {
                return;
            }
            if expression.operator == UnaryOperator::Delete
                && matches!(unwrap(&expression.argument), Expression::Identifier(id)
                    if id.name == "Array" && id.reference_id.get()
                        .and_then(|id| self.scoping.get_reference(id).symbol_id())
                        .is_none())
            {
                self.observes = true;
            }
            walk::walk_unary_expression(self, expression);
        }

        fn visit_identifier_reference(&mut self, id: &IdentifierReference<'a>) {
            let name = id.name.as_str();
            if let Some(reference) = id
                .reference_id
                .get()
                .map(|id| self.scoping.get_reference(id))
                && reference.symbol_id().is_none()
            {
                self.observes |= if name == "Array" {
                    reference.is_write()
                } else {
                    realm_binding(name)
                        || (reference.is_write()
                            && (name != "arguments" || self.ordinary_depth == 0)
                            && !is_host_global(name))
                };
            }
        }
    }

    let mut observations = Observations {
        scoping,
        observes: false,
        ordinary_depth: 0,
        script: program.source_type.is_script(),
        is_console_require,
    };
    observations.visit_program(program);
    observations.observes
}
