//! Reusable NumberFormat state whose JavaScript object cannot be observed.

use oxc_ast_visit::{Visit, walk};
use oxc_syntax::reference::ReferenceId;
use std::collections::HashSet;

use super::*;

#[derive(Clone)]
enum NumberPlan {
    EnUs(Option<String>),
    Resolved(Option<String>),
}

#[derive(Default)]
pub(super) struct PrivateFormatters {
    bindings: HashMap<SymbolId, NumberPlan>,
    constructors: HashMap<u32, NumberPlan>,
}

pub(super) fn collect(program: &Program<'_>, scoping: &Scoping) -> PrivateFormatters {
    if !scoping.root_unresolved_references().contains_key("Intl") {
        return PrivateFormatters::default();
    }

    struct Uses<'s> {
        scope: &'s Scoping,
        candidates: HashMap<SymbolId, (u32, NumberPlan)>,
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
                && matches!(member.property.name.as_str(), "format" | "formatToParts")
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
            result.bindings.insert(symbol, mode.clone());
            result.constructors.insert(start, mode);
        }
    }
    result
}

fn candidate(constructor: &NewExpression<'_>, scope: &Scoping) -> Option<NumberPlan> {
    if iterators::has_spread(&constructor.arguments) {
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
    let arguments = constructor.arguments.as_slice();
    match arguments {
        [locale, Argument::ObjectExpression(options)] => {
            let skeleton = Some(intl_number::number_skeleton(options)?);
            if super::intl::default_en_us(std::slice::from_ref(locale)) {
                Some(NumberPlan::EnUs(skeleton))
            } else {
                Some(NumberPlan::Resolved(skeleton))
            }
        }
        _ if super::intl::default_en_us(arguments) => Some(NumberPlan::EnUs(None)),
        [] | [_] => Some(NumberPlan::Resolved(None)),
        _ => None,
    }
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
        if matches!(
            mode,
            NumberPlan::EnUs(Some(_)) | NumberPlan::Resolved(Some(_))
        ) && self.intl_prototype_observable()
        {
            return unsupported(constructor.span, "Intl.NumberFormat constructor options");
        }
        let value = match mode {
            NumberPlan::EnUs(_) => self.undefined(),
            NumberPlan::Resolved(_) => {
                let locales = constructor.arguments.get(..1).unwrap_or_default();
                let mut tags = self.call_arguments(locales)?.into_iter();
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
        if !matches!(member.property.name.as_str(), "format" | "formatToParts")
            || member.optional
            || call.optional
        {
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
        let mode = mode.clone();
        let state = self.expr(&member.object)?;
        let mut arguments = self.call_arguments(&call.arguments)?.into_iter();
        let value = arguments.next().unwrap_or_else(|| self.undefined());
        let parts = member.property.name == "formatToParts";
        let op = match mode {
            NumberPlan::EnUs(skeleton) => format!(
                "dyn.intl.number_en_us {value}{}",
                intl_number::number_attributes(skeleton.as_deref(), parts)
            ),
            NumberPlan::Resolved(skeleton) => {
                let attributes = intl_number::number_attributes(skeleton.as_deref(), parts);
                format!("dyn.intl.number_at_locale {state}, {value}{attributes}")
            }
        };
        Ok(Some(self.checked_object_op(op)))
    }
}
