//! Lower provably selected arms without requiring a value from the dead arm.
use super::*;

pub(super) fn boolean_literal(expr: &Expression<'_>) -> Option<bool> {
    match unwrap(expr) {
        Expression::BooleanLiteral(literal) => Some(literal.value),
        _ => None,
    }
}

/// Types of globals supplied by the default Node host profile.
pub(super) fn node_global_type(name: &str) -> Option<&'static [u8]> {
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

impl FnGen<'_, '_, '_> {
    pub(super) fn static_node_global_type(&self, name: &str) -> Option<&'static [u8]> {
        if self.reads_realm_globals()
            || self.m.has_dynamic_constructor
            || self.m.eval_entry.is_some()
            || self
                .m
                .linked
                .is_some_and(|link| !link.graph.ffi_link_paths.is_empty())
        {
            return None;
        }
        node_global_type(name)
    }
}
