//! Binding-time analysis for the immutable string subset of ESM evaluation.

use super::*;
use crate::modules::{LinkedBinding, Slot};

type Image = HashMap<SymbolId, String>;
const MAX_DEPTH: usize = 32;
const MAX_SOURCE: usize = 128 * 1024;
const MAX_MODULE_IMAGE: usize = 64 * 1024;
const MAX_IMAGE: usize = 1024 * 1024;

pub(super) fn collect(graph: &Graph<'_>, linked: &[Linked<'_>]) -> HashMap<ModuleId, Image> {
    let linked: HashMap<_, _> = linked.iter().map(|link| (link.id, link)).collect();
    let mut evaluator = Evaluator {
        graph,
        linked,
        modules: HashMap::new(),
        remaining: MAX_IMAGE,
    };
    for id in 0..graph.module_count() {
        evaluator.visit(id, MAX_DEPTH);
    }
    evaluator
        .modules
        .into_iter()
        .filter_map(|(id, image)| Some((id, image?)))
        .collect()
}

struct Evaluator<'g, 's> {
    graph: &'g Graph<'g>,
    linked: HashMap<ModuleId, &'s Linked<'g>>,
    // A module under evaluation is already present with no image. An import
    // back to it rejects the cycle and preserves runtime TDZ checks.
    modules: HashMap<ModuleId, Option<Image>>,
    remaining: usize,
}

impl Evaluator<'_, '_> {
    fn visit(&mut self, id: ModuleId, depth: usize) -> bool {
        if let Some(image) = self.modules.get(&id) {
            return image.is_some();
        }
        if depth == 0 || self.remaining == 0 {
            return false;
        }
        self.modules.insert(id, None);
        let Some(image) = self.evaluate(id, depth) else {
            return false;
        };
        let size: usize = image.values().map(|text| text.len().max(1)).sum();
        if size > self.remaining {
            return false;
        }
        self.remaining -= size;
        self.modules.insert(id, Some(image));
        true
    }

    fn evaluate(&mut self, id: ModuleId, depth: usize) -> Option<Image> {
        let graph = self.graph;
        let linked = *self.linked.get(&id)?;
        if !graph.is_module(id) || graph.source_text(id).len() > MAX_SOURCE {
            return None;
        }
        let (program, scoping) = graph.syntax(id);
        if !program.directives.is_empty() {
            return None;
        }
        for dep in graph.static_dependencies(id) {
            if !self.visit(dep, depth - 1) {
                return None;
            }
        }

        let mut image = Image::new();
        let mut remaining = MAX_MODULE_IMAGE;
        for statement in &program.body {
            let declaration = match statement {
                Statement::ImportDeclaration(_)
                | Statement::ExportNamedDeclaration(_)
                | Statement::EmptyStatement(_) => continue,
                Statement::VariableDeclaration(declaration) => declaration,
                Statement::ExportDeclaration(export) => {
                    let Declaration::VariableDeclaration(declaration) = &export.declaration else {
                        return None;
                    };
                    declaration
                }
                _ => return None,
            };
            if declaration.kind != VariableDeclarationKind::Const || declaration.declare {
                return None;
            }
            for item in &declaration.declarations {
                let BindingPattern::BindingIdentifier(binding) = &item.id else {
                    return None;
                };
                let lookup = |reference: &IdentifierReference<'_>| -> Option<&str> {
                    let symbol = scoping
                        .get_reference(reference.reference_id.get()?)
                        .symbol_id()?;
                    match linked.imports.get(&symbol) {
                        Some(LinkedBinding::Slot {
                            slot: Slot::Binding(module, binding),
                            ..
                        }) => self
                            .modules
                            .get(module)?
                            .as_ref()?
                            .get(binding)
                            .map(String::as_str),
                        Some(_) => None,
                        None => image.get(&symbol).map(String::as_str),
                    }
                };
                let mut value = String::new();
                append(
                    item.init.as_ref()?,
                    &lookup,
                    &mut value,
                    remaining,
                    MAX_DEPTH,
                )?;
                remaining -= value.len().max(1);
                image.insert(binding.symbol_id.get()?, value);
            }
        }
        Some(image)
    }
}

fn append<'s>(
    expression: &Expression<'_>,
    lookup: &impl Fn(&IdentifierReference<'_>) -> Option<&'s str>,
    out: &mut String,
    limit: usize,
    depth: usize,
) -> Option<()> {
    if depth == 0 || out.len() >= limit {
        return None;
    }
    let text = match expression {
        Expression::StringLiteral(literal) => literal.value.as_str()?,
        Expression::Identifier(reference) => lookup(reference)?,
        Expression::ParenthesizedExpression(paren) => {
            return append(&paren.expression, lookup, out, limit, depth - 1);
        }
        Expression::BinaryExpression(binary) if binary.operator == BinaryOperator::Addition => {
            append(&binary.left, lookup, out, limit, depth - 1)?;
            return append(&binary.right, lookup, out, limit, depth - 1);
        }
        _ => return None,
    };
    if text.len() > limit - out.len() || !text.is_ascii() {
        return None;
    }
    out.push_str(text);
    Some(())
}
