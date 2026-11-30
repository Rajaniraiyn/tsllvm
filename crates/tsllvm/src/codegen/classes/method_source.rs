use oxc_ast::ast::{MethodDefinition, Program};
use oxc_span::Span;
use oxc_syntax::identifier::is_white_space;
use oxc_syntax::line_terminator::is_line_terminator;

pub(super) fn source_span(method: &MethodDefinition<'_>, program: &Program<'_>) -> Span {
    let span = method.span;
    let source = program.source_text;
    if !method.r#static || !source[span.start as usize..].starts_with("static") {
        return span;
    }

    // Static belongs to the class element. Preserve the MethodDefinition text
    // starting at its first token, including comments inside that definition.
    let mut start = span.start as usize + "static".len();
    let first_comment = program
        .comments
        .partition_point(|comment| (comment.span.start as usize) < start);
    let mut comments = program.comments[first_comment..].iter();
    loop {
        let rest =
            source[start..].trim_start_matches(|c| is_white_space(c) || is_line_terminator(c));
        start = source.len() - rest.len();
        let Some(comment) = comments
            .next()
            .filter(|comment| comment.span.start as usize == start)
        else {
            return Span::new(start as u32, span.end);
        };
        start = comment.span.end as usize;
    }
}
