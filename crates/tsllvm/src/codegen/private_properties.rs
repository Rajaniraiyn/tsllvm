//! Diagnostic flow for ordinary literals whose own data properties stay private.

use std::collections::HashSet;

use oxc_ast_visit::{Visit, walk};
use oxc_syntax::reference::ReferenceId;

use super::*;

#[derive(Default)]
pub(super) struct PrivateProperties {
    pub(super) literals: HashMap<u32, SymbolId>,
    pub(super) reads: HashMap<(u32, u32), SymbolId>,
}

struct Candidate<'a> {
    literal: u32,
    // Calling an arrow through a member reference cannot expose its receiver.
    fields: HashMap<&'a str, bool>,
}

fn candidate<'a>(object: &ObjectExpression<'a>) -> Option<Candidate<'a>> {
    let mut fields = HashMap::new();
    for property in &object.properties {
        let ObjectPropertyKind::ObjectProperty(property) = property else {
            return None;
        };
        let PropertyKey::StaticIdentifier(key) = &property.key else {
            return None;
        };
        let name = key.name.as_str();
        if property.kind != PropertyKind::Init
            || name == "__proto__"
            || fields
                .insert(
                    name,
                    matches!(
                        unwrap(&property.value),
                        Expression::ArrowFunctionExpression(_)
                    ),
                )
                .is_some()
        {
            return None;
        }
    }
    Some(Candidate {
        literal: object.span.start,
        fields,
    })
}

fn member_use<'a>(expression: &Expression<'a>) -> Option<(ReferenceId, &'a str, Span)> {
    let Expression::StaticMemberExpression(member) = unwrap(expression) else {
        return None;
    };
    let Expression::Identifier(id) = unwrap(&member.object) else {
        return None;
    };
    (!member.optional).then_some((
        id.reference_id.get()?,
        member.property.name.as_str(),
        member.span,
    ))
}

pub(super) fn collect<'a>(program: &'a Program<'a>, module: &Module<'a, '_>) -> PrivateProperties {
    struct Uses<'a> {
        candidates: HashMap<SymbolId, Candidate<'a>>,
        reads: HashMap<ReferenceId, (&'a str, Span)>,
        receiver_calls: HashSet<ReferenceId>,
        writes: HashSet<ReferenceId>,
    }

    impl<'a> Visit<'a> for Uses<'a> {
        fn visit_variable_declaration(&mut self, declaration: &VariableDeclaration<'a>) {
            if declaration.kind == VariableDeclarationKind::Const {
                for binding in &declaration.declarations {
                    if let Some(id) = binding.id.get_binding_identifier()
                        && let Some(symbol) = id.symbol_id.get()
                        && let Some(Expression::ObjectExpression(object)) =
                            binding.init.as_ref().map(unwrap)
                        && let Some(candidate) = candidate(object)
                    {
                        self.candidates.insert(symbol, candidate);
                    }
                }
            }
            walk::walk_variable_declaration(self, declaration);
        }

        fn visit_expression(&mut self, expression: &Expression<'a>) {
            if let Some((id, name, span)) = member_use(expression) {
                self.reads.insert(id, (name, span));
            }
            walk::walk_expression(self, expression);
        }

        fn visit_call_expression(&mut self, call: &CallExpression<'a>) {
            if let Some((id, _, _)) = member_use(&call.callee) {
                self.receiver_calls.insert(id);
            }
            walk::walk_call_expression(self, call);
        }

        fn visit_tagged_template_expression(&mut self, tag: &TaggedTemplateExpression<'a>) {
            if let Some((id, _, _)) = member_use(&tag.tag) {
                self.receiver_calls.insert(id);
            }
            walk::walk_tagged_template_expression(self, tag);
        }

        fn visit_unary_expression(&mut self, unary: &UnaryExpression<'a>) {
            if unary.operator == UnaryOperator::Delete
                && let Some((id, _, _)) = member_use(&unary.argument)
            {
                self.writes.insert(id);
            }
            walk::walk_unary_expression(self, unary);
        }

        fn visit_simple_assignment_target(&mut self, target: &SimpleAssignmentTarget<'a>) {
            if let Some((id, _, _)) = target.get_expression().and_then(member_use) {
                self.writes.insert(id);
            }
            walk::walk_simple_assignment_target(self, target);
        }
    }

    if module.has_eval || module.eval_entry.is_some() || module.exposes_script_bindings() {
        return PrivateProperties::default();
    }
    let mut uses = Uses {
        candidates: HashMap::new(),
        reads: HashMap::new(),
        receiver_calls: HashSet::new(),
        writes: HashSet::new(),
    };
    uses.visit_program(program);
    let mut result = PrivateProperties::default();
    for (symbol, candidate) in uses.candidates {
        if module.scoping.symbol_is_mutated(symbol)
            || module
                .linked
                .is_some_and(|link| link.exports.contains(&symbol))
        {
            continue;
        }
        let references = module.scoping.get_resolved_reference_ids(symbol);
        if references.is_empty()
            || !references.iter().all(|id| {
                !uses.writes.contains(id)
                    && uses.reads.get(id).is_some_and(|(name, _)| {
                        candidate
                            .fields
                            .get(name)
                            .is_some_and(|arrow| *arrow || !uses.receiver_calls.contains(id))
                    })
            })
        {
            continue;
        }
        result.literals.insert(candidate.literal, symbol);
        for id in references {
            let (_, span) = uses.reads[id];
            result.reads.insert((span.start, span.end), symbol);
        }
    }
    result
}
