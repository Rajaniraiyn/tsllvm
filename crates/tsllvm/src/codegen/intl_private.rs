//! Reusable NumberFormat state whose JavaScript object cannot be observed.

use oxc_ast_visit::{Visit, walk};
use oxc_syntax::reference::ReferenceId;
use std::collections::HashSet;

use super::*;

#[derive(Clone, Copy)]
enum NumberLocale {
    EnUs,
    Resolved,
}

#[derive(Default)]
pub(super) struct PrivateFormatters {
    bindings: HashMap<SymbolId, NumberLocale>,
    constructors: HashMap<u32, NumberLocale>,
}

pub(super) fn collect(program: &Program<'_>, scoping: &Scoping) -> PrivateFormatters {
    if !scoping.root_unresolved_references().contains_key("Intl") {
        return PrivateFormatters::default();
    }

    struct Uses<'s> {
        scope: &'s Scoping,
        candidates: HashMap<SymbolId, (u32, NumberLocale)>,
        format_calls: HashSet<ReferenceId>,
        exported_declaration: bool,
    }

    impl<'a> Visit<'a> for Uses<'_> {
        fn visit_export_declaration(&mut self, declaration: &ExportDeclaration<'a>) {
            let previous = self.exported_declaration;
            self.exported_declaration =
                matches!(declaration.declaration, Declaration::VariableDeclaration(_));
            walk::walk_export_declaration(self, declaration);
            self.exported_declaration = previous;
        }

        fn visit_variable_declaration(&mut self, declaration: &VariableDeclaration<'a>) {
            if declaration.kind == VariableDeclarationKind::Const && !self.exported_declaration {
                for binding in &declaration.declarations {
                    let BindingPattern::BindingIdentifier(id) = &binding.id else {
                        continue;
                    };
                    let Some(symbol) = id.symbol_id.get() else {
                        continue;
                    };
                    let Some(Expression::NewExpression(constructor)) =
                        binding.init.as_ref().map(unwrap)
                    else {
                        continue;
                    };
                    if let Some(mode) = candidate(constructor, self.scope) {
                        self.candidates
                            .insert(symbol, (constructor.span.start, mode));
                    }
                }
            }
            walk::walk_variable_declaration(self, declaration);
        }

        fn visit_call_expression(&mut self, call: &CallExpression<'a>) {
            if !call.optional
                && !iterators::has_spread(&call.arguments)
                && let Expression::StaticMemberExpression(member) = unwrap(&call.callee)
                && !member.optional
                && member.property.name == "format"
                && let Expression::Identifier(id) = unwrap(&member.object)
                && let Some(reference) = id.reference_id.get()
            {
                self.format_calls.insert(reference);
            }
            walk::walk_call_expression(self, call);
        }
    }

    let mut uses = Uses {
        scope: scoping,
        candidates: HashMap::new(),
        format_calls: HashSet::new(),
        exported_declaration: false,
    };
    uses.visit_program(program);
    let mut result = PrivateFormatters::default();
    for (symbol, (start, mode)) in uses.candidates {
        let references = scoping.get_resolved_reference_ids(symbol);
        if !references.is_empty() && references.iter().all(|id| uses.format_calls.contains(id)) {
            result.bindings.insert(symbol, mode);
            result.constructors.insert(start, mode);
        }
    }
    result
}

fn candidate(constructor: &NewExpression<'_>, scope: &Scoping) -> Option<NumberLocale> {
    if constructor.arguments.len() > 1 || iterators::has_spread(&constructor.arguments) {
        return None;
    }
    let Expression::StaticMemberExpression(member) = unwrap(&constructor.callee) else {
        return None;
    };
    let Expression::Identifier(owner) = unwrap(&member.object) else {
        return None;
    };
    if member.optional
        || member.property.name != "NumberFormat"
        || owner.name != "Intl"
        || scope
            .get_reference(owner.reference_id.get()?)
            .symbol_id()
            .is_some()
    {
        return None;
    }
    Some(if super::intl::default_en_us(&constructor.arguments) {
        NumberLocale::EnUs
    } else {
        NumberLocale::Resolved
    })
}

impl FnGen<'_, '_, '_> {
    pub(super) fn private_number_constructor(
        &mut self,
        constructor: &NewExpression<'_>,
    ) -> Result<Option<String>> {
        let Some(mode) = self
            .m
            .private_number_formatters
            .constructors
            .get(&constructor.span.start)
        else {
            return Ok(None);
        };
        if self.intl_lookup_observable() {
            return unsupported(
                constructor.span,
                "Intl.NumberFormat with an observable Intl lookup",
            );
        }
        let value = match mode {
            NumberLocale::EnUs => self.undefined(),
            NumberLocale::Resolved => {
                let mut tags = self.call_arguments(&constructor.arguments)?.into_iter();
                let tags = tags.next().unwrap_or_else(|| self.undefined());
                self.resolve_number_locale(&tags)
            }
        };
        Ok(Some(value))
    }

    pub(super) fn private_number_call(
        &mut self,
        call: &CallExpression<'_>,
    ) -> Result<Option<String>> {
        let Expression::StaticMemberExpression(member) = unwrap(&call.callee) else {
            return Ok(None);
        };
        if member.property.name != "format" || member.optional || call.optional {
            return Ok(None);
        }
        let Expression::Identifier(id) = unwrap(&member.object) else {
            return Ok(None);
        };
        let Some(mode) = self
            .symbol(id)
            .and_then(|symbol| self.m.private_number_formatters.bindings.get(&symbol))
        else {
            return Ok(None);
        };
        let mode = *mode;
        let state = self.expr(&member.object)?;
        let mut arguments = self.call_arguments(&call.arguments)?.into_iter();
        let value = arguments.next().unwrap_or_else(|| self.undefined());
        let op = match mode {
            NumberLocale::EnUs => format!("dyn.intl.number_en_us {value}"),
            NumberLocale::Resolved => format!("dyn.intl.number_at_locale {state}, {value}"),
        };
        Ok(Some(self.checked_object_op(op)))
    }
}
