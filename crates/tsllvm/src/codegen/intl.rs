//! Locale operations whose native provider is selected by the link view.
use super::*;

impl FnGen<'_, '_, '_> {
    pub(super) fn intl_call(&mut self, call: &CallExpression<'_>) -> Result<Option<String>> {
        let Expression::StaticMemberExpression(member) = unwrap(&call.callee) else {
            return Ok(None);
        };
        let Expression::Identifier(owner) = unwrap(&member.object) else {
            return Ok(None);
        };
        if owner.name != "Intl"
            || self.symbol(owner).is_some()
            || self.script_global(owner).is_some()
        {
            return Ok(None);
        }
        if member.property.name != "getCanonicalLocales" {
            return unsupported(member.span, &format!("Intl.{}", member.property.name));
        }
        // The realm observation analysis includes every statically linked
        // source module. Dynamic source has a separate realm entry, so any
        // such use prevents eliding the namespace and its property lookup.
        if self.observes_realm
            || self.m.has_eval
            || self.m.has_dynamic_constructor
            || self.m.eval_entry.is_some()
            || self
                .m
                .linked
                .is_some_and(|link| link.graph.references_eval())
            || member.optional
            || iterators::has_spread(&call.arguments)
        {
            return unsupported(
                call.span,
                "Intl.getCanonicalLocales with an observable Intl lookup",
            );
        }
        let arguments = self.call_arguments(&call.arguments)?;
        let locales = arguments
            .into_iter()
            .next()
            .unwrap_or_else(|| self.undefined());
        Ok(Some(self.checked_object_op(format!(
            "dyn.intl.canonicalize_locales {locales}"
        ))))
    }
}
