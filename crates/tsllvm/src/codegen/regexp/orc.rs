//! C ABI for the optional native RegExp compiler shared library.
#![allow(unsafe_code)]

use oxc_ast::ast::RegExpFlags;
use std::cell::RefCell;
use std::collections::HashMap;
use std::sync::{LazyLock, Mutex};
use tsllvm_regexp::{ConstructorError, compile_pattern, wtf8};

struct Matcher {
    entry: usize,
    names: Vec<u8>,
    registers: usize,
    captures: usize,
    states: usize,
}

#[derive(Default)]
struct Cache {
    sources: HashMap<Vec<u16>, HashMap<u8, Matcher>>,
    next_id: u64,
}

static CACHE: LazyLock<Mutex<Cache>> = LazyLock::new(|| Mutex::new(Cache::default()));

thread_local! {
    // The caller copies an error before its next compiler call.
    static LAST_ERROR: RefCell<Vec<u8>> = const { RefCell::new(Vec::new()) };
}

#[repr(C)]
struct MatchResult {
    matcher: usize,
    names: *const u8,
    registers: usize,
    captures: usize,
    states: usize,
    error: *const u8,
    error_len: usize,
}

#[unsafe(no_mangle)]
unsafe extern "C" fn tsllvm_regexp_compile_v1(
    source: *const u16,
    length: usize,
    flags: u8,
    helpers: *const usize,
    helper_count: usize,
    out: *mut MatchResult,
) -> i32 {
    let source = unsafe { std::slice::from_raw_parts(source, length) };
    let helpers = unsafe { std::slice::from_raw_parts(helpers, helper_count) };
    let out = unsafe { &mut *out };
    let mut cache = CACHE.lock().unwrap();
    if let Some(matcher) = cache
        .sources
        .get(source)
        .and_then(|by_flag| by_flag.get(&flags))
    {
        return publish(matcher, out);
    }

    let name = format!("tsllvm_jit_regexp_{}", cache.next_id);
    let Some(mask) = RegExpFlags::from_bits(flags) else {
        return error(out, b"invalid RegExp compiler flag bits".to_vec(), 2);
    };
    let matcher = match compile_pattern(source, mask) {
        Ok(matcher) => matcher,
        Err(ConstructorError::Syntax(message)) => return error(out, wtf8(&message), 1),
        Err(ConstructorError::Unsupported(error_value)) => {
            return error(out, error_value.message.into_bytes(), 2);
        }
    };
    cache.next_id += 1;
    let function = super::mlir::render(matcher.graph, &name);
    let entry = match unsafe { tsllvm_backend::regexp_jit::materialize(&function, &name, helpers) }
    {
        Ok(entry) => entry,
        Err(message) => return error(out, message.into_bytes(), 2),
    };
    let matcher = Matcher {
        entry,
        names: matcher.names,
        registers: matcher.registers,
        captures: matcher.captures,
        states: matcher.states,
    };
    let status = publish(&matcher, out);
    cache
        .sources
        .entry(source.to_vec())
        .or_default()
        .insert(flags, matcher);
    status
}

fn publish(matcher: &Matcher, out: &mut MatchResult) -> i32 {
    out.matcher = matcher.entry;
    out.names = matcher.names.as_ptr();
    out.registers = matcher.registers;
    out.captures = matcher.captures;
    out.states = matcher.states;
    0
}

fn error(out: &mut MatchResult, message: Vec<u8>, status: i32) -> i32 {
    LAST_ERROR.with_borrow_mut(|bytes| {
        *bytes = message;
        out.error = bytes.as_ptr();
        out.error_len = bytes.len();
    });
    status
}
