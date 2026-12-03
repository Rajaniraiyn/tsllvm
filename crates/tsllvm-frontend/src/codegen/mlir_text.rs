//! MLIR text helpers: SSA and block names, instruction emission and literals.

use super::*;

pub(super) struct FunctionBuilder<'a> {
    name: &'a str,
    arguments: &'a str,
    result: Option<&'a str>,
    private: bool,
    closed: bool,
}

impl<'a> FunctionBuilder<'a> {
    pub(super) fn new(name: &'a str) -> Self {
        Self {
            name,
            arguments: "",
            result: None,
            private: false,
            closed: false,
        }
    }

    pub(super) fn dyn_value(name: &'a str) -> Self {
        Self::new(name).returns(Some("!dyn.value"))
    }

    pub(super) fn closure(name: &'a str) -> Self {
        Self::dyn_value(name).arguments(
            "%self: !dyn.value, %receiver: !dyn.value, %args: !dyn.args, %argc: i64, %new_target: !dyn.value",
        )
    }

    pub(super) fn arguments(mut self, arguments: &'a str) -> Self {
        self.arguments = arguments;
        self
    }

    pub(super) fn returns(mut self, result: Option<&'a str>) -> Self {
        self.result = result;
        self
    }

    pub(super) fn private(mut self, private: bool) -> Self {
        self.private = private;
        self
    }

    pub(super) fn closed(mut self, closed: bool) -> Self {
        self.closed = closed;
        self
    }

    fn signature(&self, out: &mut String) {
        let visibility = if self.private { "private " } else { "" };
        let _ = write!(
            out,
            "func.func {visibility}@{}({})",
            self.name, self.arguments
        );
        if let Some(result) = self.result {
            let _ = write!(out, " -> {result}");
        }
        if self.closed {
            out.push_str(" attributes {dyn.closed}");
        }
    }

    pub(super) fn declare(&self, out: &mut String) {
        self.signature(out);
        out.push('\n');
    }

    pub(super) fn begin(&self, out: &mut String) {
        self.signature(out);
        out.push_str(" {\n");
    }

    pub(super) fn end(out: &mut String, location: Option<Location<'_>>) {
        if let Some(location) = location {
            location.op(out, "}");
        } else {
            out.push_str("}\n");
        }
    }

    pub(super) fn write(&self, out: &mut String, body: &str) {
        self.begin(out);
        out.push_str(body);
        Self::end(out, None);
    }

    pub(super) fn return_value(&self, out: &mut String, value: &str) {
        let result = self.result.expect("function result type");
        let _ = writeln!(out, "    return {value} : {result}");
    }

    pub(super) fn return_void(out: &mut String) {
        out.push_str("    return\n");
    }
}

pub(super) fn sanitize(name: &str) -> String {
    name.chars()
        .map(|c| {
            if c.is_ascii_alphanumeric() || c == '_' {
                c
            } else {
                '_'
            }
        })
        .collect()
}

/// Escape bytes for an MLIR string literal.
pub(super) fn mlir_str(bytes: &[u8]) -> String {
    let mut s = String::with_capacity(bytes.len() + 2);
    s.push('"');
    for &b in bytes {
        if (0x20..0x7f).contains(&b) && b != b'"' && b != b'\\' {
            s.push(b as char);
        } else {
            let _ = write!(s, "\\{b:02X}");
        }
    }
    s.push('"');
    s
}

impl FnGen<'_, '_, '_> {
    pub(super) fn val(&mut self) -> String {
        self.next_val += 1;
        format!("%v{}", self.next_val)
    }

    pub(super) fn block(&mut self) -> String {
        self.next_blk += 1;
        format!("^bb{}", self.next_blk)
    }

    /// Emit an instruction. Code after a terminator goes into a fresh,
    /// unreachable block so the region stays well formed.
    pub(super) fn line(&mut self, s: String) {
        if self.terminated {
            let b = self.block();
            let _ = writeln!(self.body, "  {b}:");
            self.terminated = false;
        }
        self.m
            .locations
            .at(self.span)
            .op(&mut self.body, format_args!("    {s}"));
    }

    pub(super) fn term(&mut self, s: String) {
        self.line(s);
        self.terminated = true;
        self.reaching_stores.clear();
    }

    /// Branch to `b` unless the current block already ended.
    pub(super) fn jump(&mut self, b: &str) {
        if !self.terminated {
            self.term(format!("cf.br {b}"));
        }
    }

    /// Open block `b`, falling through into it from the current block.
    pub(super) fn start(&mut self, b: &str) {
        if !self.terminated {
            self.line(format!("cf.br {b}"));
        }
        let _ = writeln!(self.body, "  {b}:");
        self.terminated = false;
        self.reaching_stores.clear();
    }

    /// Start a block that receives one !dyn.value argument.
    pub(super) fn start_with_arg(&mut self, b: &str) -> String {
        debug_assert!(self.terminated);
        let v = self.val();
        let _ = writeln!(self.body, "  {b}({v}: !dyn.value):");
        self.terminated = false;
        v
    }

    pub(super) fn op(&mut self, text: String) -> String {
        let v = self.val();
        self.line(format!("{v} = {text}"));
        v
    }

    /// Track bounds for ToString on known primitive SSA values. A bounded
    /// addition whose operands fit cannot produce the string-length error.
    pub(super) fn bounded(&mut self, text: String, max_len: u32) -> String {
        let value = self.op(text);
        self.flow.seed(self.value_flow(&value), Fact::Primitive);
        self.string_bounds.insert(value.clone(), max_len);
        value
    }

    pub(super) fn undefined(&mut self) -> String {
        self.bounded(dyn_op_name!(Undefined).into(), 9)
    }
    pub(super) fn hole(&mut self) -> String {
        self.op(dyn_op_name!(Hole).into())
    }
    pub(super) fn number(&mut self, d: f64) -> String {
        self.bounded(
            format!(
                "{dyn_op_number} 0x{:016X}",
                d.to_bits(),
                dyn_op_number = crate::dyn_ops::DynOp::Number
            ),
            40,
        )
    }
    pub(super) fn string(&mut self, bytes: &[u8]) -> String {
        let value = self.bounded(
            format!(
                "{dyn_op_string} {}",
                mlir_str(bytes),
                dyn_op_string = crate::dyn_ops::DynOp::String
            ),
            bytes.len() as u32,
        );
        self.constant_strings.insert(value.clone(), bytes.to_vec());
        value
    }
}
