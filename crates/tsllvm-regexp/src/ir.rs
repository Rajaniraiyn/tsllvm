//! Ordered matcher control flow. Values are local to one block.
#[derive(Clone, Copy)]
pub enum Value {
    Constant(u64),
    Local(usize),
}

#[derive(Clone, Copy)]
pub enum Target {
    Block(usize),
    Fail,
}

#[derive(Clone, Copy)]
pub enum Action {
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
}

#[derive(Clone, Copy)]
pub enum Predicate {
    NotEqual,
    Less,
    AtLeast,
}

pub enum Instruction {
    Step(Action, Value, Value),
    Character(Vec<(u32, u32)>, u64),
    Compare(Predicate, Value, Value),
    Or(Value, Value),
    Add(Value, Value),
}

pub enum Exit {
    Match,
    Jump(Target),
    Branch(Value, Target, Target),
    Switch(Value, Vec<(u64, usize)>),
}

pub struct Block {
    pub instructions: Vec<Instruction>,
    pub exit: Exit,
}

pub struct Graph {
    pub blocks: Vec<Block>,
    pub entry: usize,
    pub resumptions: Vec<usize>,
}

impl Block {
    pub(super) fn jump(target: Target) -> Self {
        Self {
            instructions: Vec::new(),
            exit: Exit::Jump(target),
        }
    }
}
