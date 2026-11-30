use std::path::Path;

pub(crate) struct LineIndex(Vec<usize>);

impl LineIndex {
    pub(crate) fn new(source: &str) -> Self {
        let mut starts = vec![0];
        let mut chars = source.char_indices().peekable();
        while let Some((offset, ch)) = chars.next() {
            match ch {
                '\r' if chars.peek().is_some_and(|&(_, next)| next == '\n') => {
                    chars.next();
                    starts.push(offset + 2);
                }
                '\n' | '\r' | '\u{2028}' | '\u{2029}' => starts.push(offset + ch.len_utf8()),
                _ => {}
            }
        }
        Self(starts)
    }

    pub(crate) fn location(&self, offset: usize) -> (usize, usize) {
        let line = self.0.partition_point(|&start| start <= offset);
        (line, offset - self.0[line - 1] + 1)
    }

    pub(crate) fn render(&self, path: &Path, offset: usize, code: &str, message: &str) -> String {
        let (line, col) = self.location(offset);
        format!("{}:{line}:{col}: error[{code}]: {message}", path.display())
    }
}

#[cfg(test)]
mod tests {
    use super::LineIndex;

    #[test]
    fn indexes_ecmascript_line_terminators_and_byte_columns() {
        let source = "α\r\nb\rc\u{2028}d\u{2029}e\nf";
        let index = LineIndex::new(source);
        for (line, ch) in ['α', 'b', 'c', 'd', 'e', 'f'].into_iter().enumerate() {
            assert_eq!(index.location(source.find(ch).unwrap()), (line + 1, 1));
        }
        assert_eq!(index.location(1), (1, 2));
        assert_eq!(index.location(source.len()), (6, 2));
    }
}
