//! MLIR text helpers: SSA and block names, instruction emission and literals.

use super::*;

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
        self.bounded("dyn.undefined".into(), 9)
    }
    pub(super) fn hole(&mut self) -> String {
        self.op("dyn.hole".into())
    }
    pub(super) fn number(&mut self, d: f64) -> String {
        self.bounded(format!("dyn.number 0x{:016X}", d.to_bits()), 40)
    }
    pub(super) fn string(&mut self, bytes: &[u8]) -> String {
        let value = self.bounded(
            format!("dyn.string {}", mlir_str(bytes)),
            bytes.len() as u32,
        );
        self.constant_strings.insert(value.clone(), bytes.to_vec());
        value
    }
}
