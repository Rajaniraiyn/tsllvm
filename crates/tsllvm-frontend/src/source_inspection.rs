//! Source views use the same parse goal as builds and retain source byte offsets.

use crate::parse::{parse_options, source_type};
use crate::{modules, validate_parsed};
use oxc_allocator::Allocator;
use oxc_parser::{Kind, Parser, config::RuntimeParserConfig};
use serde::Serialize;
use std::path::Path;

pub struct SourceViews {
    pub tokens: Option<String>,
    pub ast: Option<String>,
}

#[derive(Serialize)]
struct Token<'a> {
    kind: String,
    start: u32,
    end: u32,
    text: &'a str,
}

pub fn inspect(
    path: &Path,
    source: &str,
    script: bool,
    tokens: bool,
    ast: bool,
) -> Result<SourceViews, Vec<String>> {
    let goal = if script {
        source_type(path, false).with_script(true)
    } else {
        modules::entry_goal(path, source)
            .map_err(|e| vec![format!("{}:1:1: error[TSL1002]: {e}", path.display())])?
    };
    let arena = Allocator::default();
    let parsed = Parser::new(&arena, source, goal)
        .with_options(parse_options())
        .with_config(RuntimeParserConfig::new(tokens))
        .parse();
    validate_parsed(path, source, &parsed)?;
    let tokens = tokens.then(|| {
        let tokens: Vec<_> = parsed
            .tokens
            .iter()
            .filter(|token| token.kind() != Kind::Eof)
            .map(|token| Token {
                kind: token.kind().to_string(),
                start: token.start(),
                end: token.end(),
                text: &source[token.start() as usize..token.end() as usize],
            })
            .collect();
        serde_json::to_string_pretty(&tokens).expect("serializable source tokens") + "\n"
    });
    let ast = ast.then(|| {
        parsed
            .program
            .to_pretty_estree_json(goal.is_typescript(), true)
            + "\n"
    });
    Ok(SourceViews { tokens, ast })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn source_views_preserve_types_and_context_sensitive_tokens() {
        let source = "const label: string = '🧪'; const rx = /x+/u;";
        let views = inspect(Path::new("input.mts"), source, true, true, true).unwrap();
        let ast: serde_json::Value = serde_json::from_str(&views.ast.unwrap()).unwrap();
        assert_eq!(ast["type"], "Program");
        assert_eq!(
            ast["body"][0]["declarations"][0]["id"]["typeAnnotation"]["typeAnnotation"]["type"],
            "TSStringKeyword"
        );
        let tokens: Vec<serde_json::Value> = serde_json::from_str(&views.tokens.unwrap()).unwrap();
        let regex = tokens
            .iter()
            .find(|token| token["text"] == "/x+/u")
            .unwrap();
        assert_eq!(regex["start"], source.find("/x+/u").unwrap());
        assert_eq!(regex["end"], source.len() - 1);
    }
}
