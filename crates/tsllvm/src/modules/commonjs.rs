//! CommonJS wrapper recognition.

use oxc_ast::ast::*;
use oxc_ast_visit::{Visit, walk};

use super::*;

pub(crate) const WRAPPER_NAMES: &[&str] =
    &["require", "module", "exports", "__filename", "__dirname"];

pub(super) struct Require {
    pub targets: Vec<(String, RequireResolution<ModuleId>)>,
    pub direct: bool,
}

impl Graph {
    pub(super) fn find_commonjs_circular_exports(&self) -> bool {
        self.modules.iter().enumerate().any(|(importer, module)| {
            let Module::Source(source) = module else {
                return false;
            };
            source
                .record
                .requires
                .values()
                .flat_map(|request| &request.targets)
                .any(|(name, target)| {
                    target.target().copied().is_some_and(|target| {
                        if self.is_commonjs(target) {
                            self.commonjs_loader_observable()
                                || self.reaches(target, importer, &mut HashSet::new())
                        } else {
                            self.commonjs_loader_observable()
                                && self.builtin(target)
                                && !name.starts_with("node:")
                        }
                    })
                })
        })
    }

    pub(crate) fn uses_commonjs_circular_exports(&self) -> bool {
        self.commonjs_circular_exports
    }
}

pub(super) fn is_wrapper_require(callee: &Expression<'_>, scope: &Scoping) -> bool {
    matches!(callee.without_parentheses(), Expression::Identifier(id) if id.name == "require" && unresolved(scope, id))
}

fn is_wrapper_module(expr: &Expression<'_>, scope: &Scoping) -> bool {
    matches!(expr.without_parentheses(), Expression::Identifier(id) if id.name == "module" && unresolved(scope, id))
}

pub(super) fn wrapper_lexical_declaration(scoping: &Scoping) -> Option<SymbolId> {
    WRAPPER_NAMES.iter().find_map(|&name| {
        let sym = scoping.get_binding(scoping.root_scope_id(), name.into())?;
        scoping.symbol_flags(sym).is_block_scoped().then_some(sym)
    })
}

pub(super) fn wrapper_reference(scoping: &Scoping, id: &IdentifierReference<'_>) -> bool {
    if !matches!(id.name.as_str(), "require" | "module") {
        return false;
    }
    let Some(sym) = id
        .reference_id
        .get()
        .and_then(|r| scoping.get_reference(r).symbol_id())
    else {
        return true;
    };
    let flags = scoping.symbol_flags(sym);
    scoping.symbol_scope_id(sym) == scoping.root_scope_id()
        && flags.is_function_scoped_declaration()
        && !flags.is_function()
}

#[derive(Default)]
pub(super) struct Wrapper {
    pub used: bool,
    pub loader_observable: bool,
}

pub(super) fn inspect(program: &Program<'_>, scoping: &Scoping) -> Wrapper {
    let mut scan = Scan {
        scoping,
        wrapper: Wrapper::default(),
        nested: 0,
        this_depth: 0,
    };
    for &name in WRAPPER_NAMES {
        if scoping
            .get_binding(scoping.root_scope_id(), name.into())
            .is_some()
        {
            scan.wrapper.used = true;
            scan.wrapper.loader_observable |= matches!(name, "module" | "require");
        }
    }
    scan.visit_program(program);
    scan.wrapper
}

pub(super) fn unresolved(scoping: &Scoping, id: &IdentifierReference<'_>) -> bool {
    id.reference_id
        .get()
        .is_none_or(|r| scoping.get_reference(r).symbol_id().is_none())
}

struct Scan<'s> {
    scoping: &'s Scoping,
    wrapper: Wrapper,
    nested: usize,
    this_depth: usize,
}

impl<'a> Visit<'a> for Scan<'_> {
    fn visit_identifier_reference(&mut self, id: &IdentifierReference<'a>) {
        if unresolved(self.scoping, id) {
            self.wrapper.used |= WRAPPER_NAMES.contains(&id.name.as_str());
            self.wrapper.loader_observable |= matches!(id.name.as_str(), "module" | "require");
        }
    }

    fn visit_call_expression(&mut self, call: &CallExpression<'a>) {
        if is_wrapper_require(&call.callee, self.scoping) {
            self.wrapper.used = true;
            for argument in &call.arguments {
                self.visit_argument(argument);
            }
        } else {
            walk::walk_call_expression(self, call);
        }
    }

    fn visit_static_member_expression(&mut self, member: &StaticMemberExpression<'a>) {
        if member.property.name == "exports" && is_wrapper_module(&member.object, self.scoping) {
            self.wrapper.used = true;
        } else {
            walk::walk_static_member_expression(self, member);
        }
    }

    fn visit_computed_member_expression(&mut self, member: &ComputedMemberExpression<'a>) {
        if matches!(member.expression.without_parentheses(), Expression::StringLiteral(key) if key.value == "exports")
            && is_wrapper_module(&member.object, self.scoping)
        {
            self.wrapper.used = true;
        } else {
            walk::walk_computed_member_expression(self, member);
        }
    }

    fn visit_return_statement(&mut self, ret: &ReturnStatement<'a>) {
        self.wrapper.used |= self.nested == 0;
        walk::walk_return_statement(self, ret);
    }

    fn visit_function(&mut self, function: &Function<'a>, flags: oxc_syntax::scope::ScopeFlags) {
        self.nested += 1;
        self.this_depth += 1;
        walk::walk_function(self, function, flags);
        self.nested -= 1;
        self.this_depth -= 1;
    }

    fn visit_arrow_function_expression(&mut self, function: &ArrowFunctionExpression<'a>) {
        self.nested += 1;
        walk::walk_arrow_function_expression(self, function);
        self.nested -= 1;
    }

    fn visit_this_expression(&mut self, _: &ThisExpression) {
        self.wrapper.used |= self.this_depth == 0;
    }
}
