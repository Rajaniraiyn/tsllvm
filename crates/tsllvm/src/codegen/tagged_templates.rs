use oxc_ast::ast::TaggedTemplateExpression;

use super::calls::CallTargetUse;
use super::{FnGen, Result, unsupported, unwrap};
use crate::intrinsic_registry::internal_intrinsic;

impl FnGen<'_, '_, '_> {
    pub(super) fn tagged_template(
        &mut self,
        tagged: &TaggedTemplateExpression<'_>,
    ) -> Result<String> {
        if self.m.dynamic_scope.is_some() {
            return unsupported(
                tagged.span,
                "tagged templates in dynamically compiled source",
            );
        }

        let tag = unwrap(&tagged.tag);
        let (callee, receiver, _) =
            self.evaluate_call_target(tag, CallTargetUse::Property(tagged.span))?;

        // Function indices are unique across linked source modules. Repeated
        // calls and specialized entries use the same source-site identity.
        let site = format!("{}:{}", self.function_id(self.idx), tagged.span.start);
        let mut literals = vec![self.string(site.as_bytes())];
        for element in &tagged.quasi.quasis {
            let cooked = match element.value.cooked {
                Some(value) => self.string(value.as_bytes()),
                None => self.undefined(),
            };
            literals.push(cooked);
            literals.push(self.string(element.value.raw.as_bytes()));
        }
        let template = self.native_intrinsic_call(internal_intrinsic("template_object"), &literals);
        let mut args = vec![template];
        for expression in &tagged.quasi.expressions {
            args.push(self.expr(expression)?);
        }
        Ok(self.checked_value_call(tag, &callee, Some(&receiver), &args, tagged.span))
    }
}
