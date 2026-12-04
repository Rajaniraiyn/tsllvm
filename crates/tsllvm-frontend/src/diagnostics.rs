use oxc_span::{LabeledSpan, Span};
use std::path::Path;

/// The span of a diagnostic's first label, or an empty span at offset 0.
pub(crate) fn first_label_span(labels: &[LabeledSpan]) -> Span {
    labels.first().map_or(Span::default(), LabeledSpan::span)
}

#[derive(Debug, Clone)]
pub(crate) struct CompileError {
    pub span: Span,
    pub message: String,
}

pub(crate) struct LineIndex(Vec<(usize, usize)>);

impl LineIndex {
    pub(crate) fn new(source: &str) -> Self {
        let mut starts = vec![(0, 0)];
        let mut utf16 = 0;
        let mut chars = source.char_indices().peekable();
        while let Some((offset, ch)) = chars.next() {
            utf16 += ch.len_utf16();
            match ch {
                '\r' if chars.peek().is_some_and(|&(_, next)| next == '\n') => {
                    chars.next();
                    utf16 += 1;
                    starts.push((offset + 2, utf16));
                }
                '\n' | '\r' | '\u{2028}' | '\u{2029}' => {
                    starts.push((offset + ch.len_utf8(), utf16));
                }
                _ => {}
            }
        }
        Self(starts)
    }

    pub(crate) fn location(&self, offset: usize) -> (usize, usize) {
        let line = self.0.partition_point(|&(start, _)| start <= offset);
        (line, offset - self.0[line - 1].0 + 1)
    }

    pub(crate) fn position<'a>(&self, path: &'a Path, offset: usize) -> Position<'a> {
        let (line, column) = self.location(offset);
        Position { path, line, column }
    }

    pub(crate) fn source_line<'a>(&self, source: &'a str, offset: usize) -> SourceLine<'a> {
        let (number, column) = self.location(offset.min(source.len()));
        let (start, utf16_start) = self.0[number - 1];
        let end = self.0.get(number).map_or(source.len(), |&(end, _)| end);
        let text = source[start..end].trim_end_matches(['\r', '\n', '\u{2028}', '\u{2029}']);
        SourceLine {
            number,
            text,
            byte_column: column,
            utf16_start,
        }
    }

    pub(crate) fn render(
        &self,
        path: &Path,
        source: &str,
        offset: usize,
        code: &str,
        message: &str,
    ) -> String {
        let line = self.source_line(source, offset);
        let position = Position {
            path,
            line: line.number,
            column: line.byte_column,
        };
        let indent: String = line
            .text
            .char_indices()
            .take_while(|&(offset, _)| offset < position.column - 1)
            .map(|(_, ch)| if ch == '\t' { '\t' } else { ' ' })
            .collect();
        format!(
            "{position}: error[{code}]: {message}\n  {}\n  {indent}^",
            line.text
        )
    }
}

pub(crate) struct SourceLine<'a> {
    pub(crate) number: usize,
    pub(crate) text: &'a str,
    byte_column: usize,
    pub(crate) utf16_start: usize,
}

impl<'a> SourceLine<'a> {
    /// Text before a source span whose offset is a UTF-8 character boundary.
    pub(crate) fn prefix(&self) -> &'a str {
        &self.text[..(self.byte_column - 1).min(self.text.len())]
    }
}

pub(crate) struct Position<'a> {
    pub(crate) path: &'a Path,
    pub(crate) line: usize,
    pub(crate) column: usize,
}

impl std::fmt::Display for Position<'_> {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "{}:{}:{}", self.path.display(), self.line, self.column)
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
