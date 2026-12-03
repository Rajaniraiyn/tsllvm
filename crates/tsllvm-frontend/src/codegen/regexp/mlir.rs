use super::*;
use tsllvm_regexp::ir::{Exit, Graph, Instruction, Predicate, Target, Value};

pub(super) fn render(graph: Graph, name: &str) -> String {
    let mut out = String::new();
    FunctionBuilder::new(name)
        .arguments("%rx: !llvm.ptr")
        .returns(Some("i32"))
        .private(true)
        .begin(&mut out);
    let _ = writeln!(
        out,
        "    %zero = arith.constant 0 : i64\n    %yes = arith.constant 1 : i32\n    %no = arith.constant 0 : i32\n    cf.br ^r{}",
        graph.entry
    );
    for (id, block) in graph.blocks.into_iter().enumerate() {
        let _ = writeln!(out, "  ^r{id}:");
        let mut renderer = Renderer {
            out: &mut out,
            id,
            constants: 0,
        };
        for (index, op) in block.instructions.into_iter().enumerate() {
            renderer.instruction(index, op);
        }
        renderer.exit(block.exit);
    }
    if graph.resumptions.is_empty() {
        out.push_str("  ^fail:\n    return %no : i32\n");
    } else {
        out.push_str(concat!(
            "  ^fail:\n    %resume = ",
            dyn_op_name!(RegExpStep),
            " \"pop\" %rx, %zero, %zero\n    cf.switch %resume : i64, [\n      default: ^miss"
        ));
        for target in graph.resumptions {
            let _ = write!(out, ",\n      {target}: ^r{target}");
        }
        out.push_str("\n    ]\n  ^miss:\n    return %no : i32\n");
    }
    FunctionBuilder::end(&mut out, None);
    out
}

struct Renderer<'a> {
    out: &'a mut String,
    id: usize,
    constants: usize,
}

impl Renderer<'_> {
    fn value(&mut self, value: Value) -> String {
        let id = self.id;
        match value {
            Value::Constant(0) => "%zero".into(),
            Value::Constant(value) => {
                let name = format!("%c{id}_{}", self.constants);
                self.constants += 1;
                let _ = writeln!(
                    self.out,
                    "    {name} = arith.constant {} : i64",
                    value as i64
                );
                name
            }
            Value::Local(index) => format!("%r{id}_{index}"),
        }
    }

    fn instruction(&mut self, index: usize, op: Instruction) {
        let text = match op {
            Instruction::Step(action, a, b) => {
                let name = action.name();
                format!(
                    "{dyn_op_reg_exp_step} \"{name}\" %rx, {}, {}",
                    self.value(a),
                    self.value(b),
                    dyn_op_reg_exp_step = crate::dyn_ops::DynOp::RegExpStep
                )
            }
            Instruction::Character(ranges, mode) => {
                let bytes: Vec<_> = ranges
                    .into_iter()
                    .flat_map(|(lo, hi)| lo.to_le_bytes().into_iter().chain(hi.to_le_bytes()))
                    .collect();
                format!(
                    "{dyn_op_reg_exp_character} %rx, {}, {mode}",
                    mlir_str(&bytes),
                    dyn_op_reg_exp_character = crate::dyn_ops::DynOp::RegExpCharacter
                )
            }
            Instruction::Compare(predicate, a, b) => {
                let predicate = match predicate {
                    Predicate::NotEqual => "ne",
                    Predicate::Less => "ult",
                    Predicate::AtLeast => "uge",
                };
                format!(
                    "arith.cmpi {predicate}, {}, {} : i64",
                    self.value(a),
                    self.value(b)
                )
            }
            Instruction::Or(a, b) => format!("arith.ori {}, {} : i1", self.value(a), self.value(b)),
            Instruction::Add(a, b) => {
                format!("arith.addi {}, {} : i64", self.value(a), self.value(b))
            }
        };
        let _ = writeln!(self.out, "    %r{}_{index} = {text}", self.id);
    }

    fn exit(&mut self, exit: Exit) {
        match exit {
            Exit::Match => self.out.push_str("    return %yes : i32\n"),
            Exit::Jump(next) => {
                let _ = writeln!(self.out, "    cf.br {}", label(next));
            }
            Exit::Branch(cond, yes, no) => {
                let cond = self.value(cond);
                let _ = writeln!(
                    self.out,
                    "    cf.cond_br {cond}, {}, {}",
                    label(yes),
                    label(no)
                );
            }
            Exit::Switch(value, cases) => {
                let value = self.value(value);
                let _ = write!(self.out, "    cf.switch {value} : i64, [default: ^fail");
                for (point, target) in cases {
                    let _ = write!(self.out, ", {point}: ^r{target}");
                }
                self.out.push_str("]\n");
            }
        }
    }
}

fn label(target: Target) -> String {
    match target {
        Target::Block(id) => format!("^r{id}"),
        Target::Fail => "^fail".into(),
    }
}
