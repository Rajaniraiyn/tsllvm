//! Compile the shared matcher graph using the linked program's native emitter.
#![allow(unsafe_code)]

use crate::{
    CompiledMatcher, ConstructorError, RegExpFlags, compile_pattern,
    ir::{Action, Exit, Graph, Instruction, Predicate, Target, Value},
    wtf8,
};
use std::{
    cell::RefCell,
    collections::HashMap,
    sync::{LazyLock, Mutex},
};

#[repr(C)]
struct Operand {
    immediate: u64,
    slot: usize,
}

impl From<Value> for Operand {
    fn from(value: Value) -> Self {
        match value {
            Value::Constant(immediate) => Self {
                immediate,
                slot: usize::MAX,
            },
            Value::Local(slot) => Self { immediate: 0, slot },
        }
    }
}

// The ordering of these tags follows runtime/tsllvm_regexp_native.h.
#[repr(u32)]
enum Op {
    Get,
    Set,
    Clear,
    Depth,
    Truncate,
    Push,
    Pop,
    Visit,
    Read,
    Assert,
    Reference,
    Character,
    NotEqual,
    Less,
    AtLeast,
    Or,
    Add,
}

#[repr(C)]
struct NativeInstruction {
    op: Op,
    a: Operand,
    b: Operand,
    ranges: *const u8,
    range_count: usize,
}

impl NativeInstruction {
    fn new(op: Op, a: Value, b: Value) -> Self {
        Self {
            op,
            a: a.into(),
            b: b.into(),
            ranges: std::ptr::null(),
            range_count: 0,
        }
    }
}

#[repr(C)]
struct Case {
    value: u64,
    target: usize,
}

#[repr(u32)]
enum Transfer {
    Return,
    Jump,
    Branch,
    Switch,
}

#[repr(C)]
struct NativeExit {
    op: Transfer,
    value: Operand,
    target: usize,
    otherwise: usize,
    cases: *const Case,
    case_count: usize,
}

impl NativeExit {
    fn new(op: Transfer, value: Value, target: usize, otherwise: usize) -> Self {
        Self {
            op,
            value: value.into(),
            target,
            otherwise,
            cases: std::ptr::null(),
            case_count: 0,
        }
    }
}

#[repr(C)]
struct Block {
    instructions: *const NativeInstruction,
    count: usize,
    exit: NativeExit,
}

// The buffers back pointers passed to the emitter for the duration of its call.
#[derive(Default)]
struct ImageInput {
    blocks: Vec<Block>,
    instructions: Vec<Vec<NativeInstruction>>,
    ranges: Vec<Vec<u8>>,
    cases: Vec<Vec<Case>>,
}

impl ImageInput {
    fn block(&mut self, instructions: Vec<NativeInstruction>, exit: NativeExit) {
        self.blocks.push(Block {
            instructions: instructions.as_ptr(),
            count: instructions.len(),
            exit,
        });
        self.instructions.push(instructions);
    }

    fn switch(
        &mut self,
        value: Value,
        cases: impl Iterator<Item = (u64, usize)>,
        fallback: usize,
    ) -> NativeExit {
        let mut cases: Vec<_> = cases
            .map(|(value, target)| Case { value, target })
            .collect();
        cases.sort_unstable_by_key(|case| case.value);
        let mut exit = NativeExit::new(Transfer::Switch, value, 0, fallback);
        exit.cases = cases.as_ptr();
        exit.case_count = cases.len();
        self.cases.push(cases);
        exit
    }

    fn instruction(&mut self, op: Instruction) -> NativeInstruction {
        match op {
            Instruction::Step(action, a, b) => {
                let op = match action {
                    Action::Get => Op::Get,
                    Action::Set => Op::Set,
                    Action::Clear => Op::Clear,
                    Action::Depth => Op::Depth,
                    Action::Truncate => Op::Truncate,
                    Action::Push => Op::Push,
                    Action::Pop => Op::Pop,
                    Action::Visit => Op::Visit,
                    Action::Read => Op::Read,
                    Action::Assert => Op::Assert,
                    Action::Reference => Op::Reference,
                };
                NativeInstruction::new(op, a, b)
            }
            Instruction::Character(ranges, mode) => {
                let count = ranges.len();
                let bytes: Vec<_> = ranges
                    .into_iter()
                    .flat_map(|(lo, hi)| lo.to_le_bytes().into_iter().chain(hi.to_le_bytes()))
                    .collect();
                let mut op = NativeInstruction::new(
                    Op::Character,
                    Value::Constant(mode),
                    Value::Constant(0),
                );
                op.ranges = bytes.as_ptr();
                op.range_count = count;
                self.ranges.push(bytes);
                op
            }
            Instruction::Compare(predicate, a, b) => {
                let op = match predicate {
                    Predicate::NotEqual => Op::NotEqual,
                    Predicate::Less => Op::Less,
                    Predicate::AtLeast => Op::AtLeast,
                };
                NativeInstruction::new(op, a, b)
            }
            Instruction::Or(a, b) => NativeInstruction::new(Op::Or, a, b),
            Instruction::Add(a, b) => NativeInstruction::new(Op::Add, a, b),
        }
    }

    fn from_graph(graph: Graph) -> Self {
        let mut result = Self::default();
        let fail = graph.blocks.len();
        let target = |target| match target {
            Target::Block(id) => id,
            Target::Fail => fail,
        };
        let zero = Value::Constant(0);
        for block in graph.blocks {
            let instructions = block
                .instructions
                .into_iter()
                .map(|op| result.instruction(op))
                .collect();
            let exit = match block.exit {
                Exit::Match => NativeExit::new(Transfer::Return, Value::Constant(1), 0, 0),
                Exit::Jump(next) => NativeExit::new(Transfer::Jump, zero, target(next), 0),
                Exit::Branch(value, yes, no) => {
                    NativeExit::new(Transfer::Branch, value, target(yes), target(no))
                }
                Exit::Switch(value, cases) => result.switch(value, cases.into_iter(), fail),
            };
            result.block(instructions, exit);
        }
        if !graph.resumptions.is_empty() {
            let dispatch = result.switch(
                Value::Local(0),
                graph.resumptions.into_iter().map(|id| (id as u64, id)),
                fail + 1,
            );
            result.block(vec![NativeInstruction::new(Op::Pop, zero, zero)], dispatch);
        }
        result.block(Vec::new(), NativeExit::new(Transfer::Return, zero, 0, 0));
        result
    }
}

type Emitter = unsafe extern "C" fn(*const Block, usize, usize, *const usize, usize) -> usize;

struct Matcher {
    entry: usize,
    names: Vec<u8>,
    registers: usize,
    captures: usize,
    states: usize,
}

type Cache = HashMap<Vec<u16>, HashMap<u8, Matcher>>;
static CACHE: LazyLock<Mutex<Cache>> = LazyLock::new(|| Mutex::new(Cache::new()));

thread_local! {
    // The caller copies the diagnostic before calling the compiler again.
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
unsafe extern "C" fn tsllvm_regexp_compile_native(
    source: *const u16,
    length: usize,
    flags: u8,
    helpers: *const usize,
    helper_count: usize,
    emit: Emitter,
    out: *mut MatchResult,
) -> i32 {
    let source = unsafe { std::slice::from_raw_parts(source, length) };
    let out = unsafe { &mut *out };
    let mut cache = CACHE.lock().unwrap();
    if let Some(matcher) = cache.get(source).and_then(|by_flag| by_flag.get(&flags)) {
        return publish(matcher, out);
    }

    let Some(mask) = RegExpFlags::from_bits(flags) else {
        return error(out, b"invalid RegExp compiler flag bits".to_vec(), 2);
    };
    let CompiledMatcher {
        graph,
        names,
        registers,
        captures,
        states,
    } = match compile_pattern(source, mask) {
        Ok(matcher) => matcher,
        Err(ConstructorError::Syntax(message)) => return error(out, wtf8(&message), 1),
        Err(ConstructorError::Unsupported(error_value)) => {
            return error(out, error_value.message.into_bytes(), 2);
        }
    };
    let start = graph.entry;
    let input = ImageInput::from_graph(graph);
    let entry = unsafe {
        emit(
            input.blocks.as_ptr(),
            input.blocks.len(),
            start,
            helpers,
            helper_count,
        )
    };
    if entry == 0 {
        return error(out, b"RegExp native code could not be created".to_vec(), 2);
    }
    let matcher = Matcher {
        entry,
        names,
        registers,
        captures,
        states,
    };
    let status = publish(&matcher, out);
    cache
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

#[cfg(all(
    target_os = "linux",
    any(target_arch = "x86_64", target_arch = "aarch64")
))]
unsafe extern "C" {
    fn tsllvm_regexp_emit_native(
        blocks: *const Block,
        count: usize,
        entry: usize,
        helpers: *const usize,
        helper_count: usize,
    ) -> usize;
}

#[cfg(all(
    target_os = "linux",
    any(target_arch = "x86_64", target_arch = "aarch64")
))]
#[unsafe(no_mangle)]
unsafe extern "C" fn tsllvm_regexp_compile_linked(
    source: *const u16,
    length: usize,
    flags: u8,
    helpers: *const usize,
    helper_count: usize,
    out: *mut MatchResult,
) -> i32 {
    unsafe {
        tsllvm_regexp_compile_native(
            source,
            length,
            flags,
            helpers,
            helper_count,
            tsllvm_regexp_emit_native,
            out,
        )
    }
}
