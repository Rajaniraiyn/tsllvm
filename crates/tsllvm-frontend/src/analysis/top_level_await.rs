use oxc_ast_visit::{Visit, walk};
use oxc_syntax::scope::ScopeFlags;

use super::*;

pub(crate) fn has_top_level_await(program: &Program<'_>) -> bool {
    #[derive(Default)]
    struct TopLevelAwait(bool);

    impl<'a> Visit<'a> for TopLevelAwait {
        fn visit_function(&mut self, _: &Function<'a>, _: ScopeFlags) {}

        fn visit_arrow_function_expression(&mut self, _: &ArrowFunctionExpression<'a>) {}

        fn visit_await_expression(&mut self, _: &AwaitExpression<'a>) {
            self.0 = true;
        }

        fn visit_for_of_statement(&mut self, node: &ForOfStatement<'a>) {
            self.0 |= node.r#await;
            walk::walk_for_of_statement(self, node);
        }
    }

    let mut visitor = TopLevelAwait::default();
    visitor.visit_program(program);
    visitor.0
}
