//! Build-time matching for dynamic import() in a closed-world package.

use std::fs;
use std::path::{Path, PathBuf};

use oxc_ast::ast::*;
use oxc_syntax::operator::BinaryOperator;

const MAX_CANDIDATES: usize = 4096;

#[derive(Clone)]
enum Part {
    Text(String),
    Any,
}

pub(super) fn candidates(expr: &Expression<'_>, importer: &Path) -> Result<Vec<String>, String> {
    let patterns = patterns(expr).ok_or_else(|| {
        "dynamic import() has no statically resolvable specifier (closed-world build, D11)"
            .to_owned()
    })?;
    let mut result = Vec::new();
    for pattern in patterns {
        let mut segments = vec![String::new()];
        for part in pattern {
            match part {
                Part::Text(text) => segments.last_mut().unwrap().push_str(&text),
                Part::Any => segments.push(String::new()),
            }
        }
        if segments.len() == 1 {
            result.push(segments.pop().unwrap());
        } else {
            match_files(importer, &segments, &mut result)?;
        }
        if result.len() > MAX_CANDIDATES {
            return Err("dynamic import() exceeds the closed-world candidate limit (D11)".into());
        }
    }
    result.sort_unstable();
    result.dedup();
    Ok(result)
}

pub(super) fn constant_specifier(expr: &Expression<'_>) -> Option<String> {
    // Unlike dynamic import, require has one synchronous target. Only
    // side-effect-free string construction can be removed from its call site.
    match expr.without_parentheses() {
        Expression::StringLiteral(s) => Some(s.value.as_str()?.into()),
        Expression::BinaryExpression(b) if b.operator == BinaryOperator::Addition => {
            let mut value = constant_specifier(&b.left)?;
            value.push_str(&constant_specifier(&b.right)?);
            Some(value)
        }
        Expression::TemplateLiteral(t) => {
            let mut value = String::new();
            for (i, quasi) in t.quasis.iter().enumerate() {
                value.push_str(quasi.value.cooked?.as_str()?);
                if let Some(expr) = t.expressions.get(i) {
                    value.push_str(&constant_specifier(expr)?);
                }
            }
            Some(value)
        }
        _ => None,
    }
}

fn patterns(expr: &Expression<'_>) -> Option<Vec<Vec<Part>>> {
    match expr.without_parentheses() {
        Expression::StringLiteral(s) => Some(vec![vec![Part::Text(s.value.as_str()?.into())]]),
        Expression::ConditionalExpression(c) => {
            let mut result = patterns(&c.consequent)?;
            result.extend(patterns(&c.alternate)?);
            (result.len() <= MAX_CANDIDATES).then_some(result)
        }
        Expression::BinaryExpression(b) if b.operator == BinaryOperator::Addition => {
            match (patterns(&b.left), patterns(&b.right)) {
                (Some(left), Some(right)) => concatenate(left, &right),
                (Some(left), None) => concatenate(left, &[vec![substitution(&b.right)]]),
                (None, Some(right)) => concatenate(vec![vec![substitution(&b.left)]], &right),
                _ => None,
            }
        }
        Expression::TemplateLiteral(t) => {
            let mut result = vec![Vec::new()];
            for (i, quasi) in t.quasis.iter().enumerate() {
                let text = quasi.value.cooked?.as_str()?;
                for alt in &mut result {
                    alt.push(Part::Text(text.into()));
                }
                if let Some(expr) = t.expressions.get(i) {
                    let suffix = patterns(expr).unwrap_or_else(|| vec![vec![substitution(expr)]]);
                    result = concatenate(result, &suffix)?;
                }
            }
            Some(result)
        }
        _ => None,
    }
}

fn substitution(expr: &Expression<'_>) -> Part {
    let text = match expr.without_parentheses() {
        Expression::BooleanLiteral(b) => b.value.to_string(),
        Expression::NullLiteral(_) => "null".into(),
        _ => return Part::Any,
    };
    Part::Text(text)
}

fn concatenate(left: Vec<Vec<Part>>, right: &[Vec<Part>]) -> Option<Vec<Vec<Part>>> {
    if left.len().checked_mul(right.len())? > MAX_CANDIDATES {
        return None;
    }
    Some(
        left.iter()
            .flat_map(|a| right.iter().map(|b| a.iter().chain(b).cloned().collect()))
            .collect(),
    )
}

fn match_files(
    importer: &Path,
    segments: &[String],
    result: &mut Vec<String>,
) -> Result<(), String> {
    let head = &segments[0];
    let tail = segments.last().unwrap();
    if !(head.starts_with("./") || head.starts_with("../"))
        || tail.rsplit('/').next().is_none_or(str::is_empty)
        || segments
            .iter()
            .any(|part| part.contains(['%', '?', '#', '\\']))
    {
        return Err(
            "dynamic import() pattern needs a package-relative path and a literal suffix (D11)"
                .into(),
        );
    }
    let separator = head.rfind('/').unwrap() + 1;
    let dir_prefix = &head[..separator];
    let parent = importer.parent().unwrap();
    let dir = parent
        .join(dir_prefix)
        .canonicalize()
        .map_err(|e| format!("cannot resolve dynamic import() directory {dir_prefix:?}: {e}"))?;
    let root = parent
        .ancestors()
        .find(|dir| dir.join("package.json").is_file())
        .unwrap_or(parent);
    if !dir.starts_with(root) {
        return Err("dynamic import() pattern leaves the package (D11)".into());
    }

    let from = result.len();
    let mut directories: Vec<PathBuf> = vec![dir.clone()];
    while let Some(current) = directories.pop() {
        for entry in fs::read_dir(&current).map_err(|e| format!("{}: {e}", current.display()))? {
            let entry = entry.map_err(|e| e.to_string())?;
            let kind = entry.file_type().map_err(|e| e.to_string())?;
            let path = entry.path();
            if kind.is_dir() && !matches!(entry.file_name().to_str(), Some("node_modules" | ".git"))
            {
                directories.push(path);
            } else if (kind.is_file() || (kind.is_symlink() && path.is_file()))
                && let Some(rel) = path.strip_prefix(&dir).ok().and_then(Path::to_str)
            {
                let name = format!(
                    "{dir_prefix}{}",
                    rel.replace(std::path::MAIN_SEPARATOR, "/")
                );
                if matches_pattern(&name, segments)
                    && path.canonicalize().is_ok_and(|path| path.starts_with(root))
                {
                    result.push(name);
                    if result.len() > MAX_CANDIDATES {
                        return Err(
                            "dynamic import() exceeds the closed-world candidate limit (D11)"
                                .into(),
                        );
                    }
                }
            }
        }
    }
    if result.len() == from {
        return Err(format!(
            "dynamic import() pattern {:?} matched no package files (D11)",
            segments.join("*")
        ));
    }
    Ok(())
}

fn matches_pattern(name: &str, segments: &[String]) -> bool {
    let Some(mut rest) = name
        .strip_prefix(&segments[0])
        .and_then(|s| s.strip_suffix(segments.last().unwrap()))
    else {
        return false;
    };
    for segment in &segments[1..segments.len() - 1] {
        let Some(index) = rest.find(segment) else {
            return false;
        };
        rest = &rest[index + segment.len()..];
    }
    true
}
