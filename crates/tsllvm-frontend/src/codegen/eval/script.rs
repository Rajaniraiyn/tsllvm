//! Ahead-of-time Script evaluation and its completion value.

use oxc_allocator::Allocator;
use oxc_ast_visit::{Visit, walk};
use oxc_span::SourceType;

use super::*;
use crate::intrinsic_registry::internal_intrinsic;

#[derive(Default)]
pub(in crate::codegen) struct EvalEntry {
    globals: Vec<(SymbolId, bool)>,
    pub(in crate::codegen) realm_variables: bool,
    pub(in crate::codegen) host_script: bool,
    pub(in crate::codegen) direct: Option<direct::DirectEntry>,
    inherited_directive: bool,
    commonjs_environment: bool,
    pub(in crate::codegen) stack_location: Option<stack_sites::EvalStackLocation>,
}

const STRICT_EVAL_DIRECTIVE: &str = "\"use strict\";\n";

fn strict_eval_source(source: &str) -> String {
    if source.starts_with("#!") {
        let end = source
            .find(['\r', '\n', '\u{2028}', '\u{2029}'])
            .unwrap_or(source.len());
        let (header, body) = source.split_at(end);
        format!("{header}\n{STRICT_EVAL_DIRECTIVE}{body}")
    } else {
        format!("{STRICT_EVAL_DIRECTIVE}{source}")
    }
}

fn duplicate_parameters<'a>(program: &'a Program<'a>, offsets: [u32; 2]) -> bool {
    struct Formals {
        offsets: [u32; 2],
        found: bool,
    }

    impl<'a> Visit<'a> for Formals {
        fn visit_formal_parameters(&mut self, params: &FormalParameters<'a>) {
            self.found |= self
                .offsets
                .iter()
                .all(|offset| (params.span.start..params.span.end).contains(offset));
            if !self.found {
                walk::walk_formal_parameters(self, params);
            }
        }
    }

    let mut formals = Formals {
        offsets,
        found: false,
    };
    formals.visit_program(program);
    formals.found
}

fn contains_direct_eval<'a>(program: &'a Program<'a>) -> bool {
    struct Calls(bool);

    impl<'a> Visit<'a> for Calls {
        fn visit_call_expression(&mut self, call: &CallExpression<'a>) {
            self.0 |= !call.optional
                && matches!(unwrap(&call.callee), Expression::Identifier(id) if id.name == "eval");
            if !self.0 {
                walk::walk_call_expression(self, call);
            }
        }
    }

    let mut calls = Calls(false);
    calls.visit_program(program);
    calls.0
}

impl Module<'_, '_> {
    pub(in crate::codegen) fn is_realm_variable(&self, symbol: SymbolId) -> bool {
        (self.eval_entry.is_some() || self.exposes_script_bindings())
            && matches!(
                self.bindings.get(&symbol),
                Some(Binding::Global { lexical: false, .. })
            )
    }

    fn realm_declarations(&self) -> Vec<(SymbolId, bool)> {
        let catch_functions: HashMap<_, _> = self
            .eval_entry
            .as_ref()
            .and_then(|entry| entry.direct.as_ref())
            .into_iter()
            .flat_map(|direct| &direct.hoist_targets)
            .filter_map(|(symbol, &slot)| {
                self.closures
                    .declarations
                    .get(symbol)
                    .map(|&function| (slot, function))
            })
            .collect();
        let mut declarations: Vec<_> = self
            .bindings
            .keys()
            .copied()
            .filter(|&symbol| self.is_realm_variable(symbol))
            .map(|symbol| {
                let function = self
                    .closures
                    .declarations
                    .get(&symbol)
                    .or_else(|| catch_functions.get(&symbol));
                let position = function.map_or(symbol.index(), |&function| {
                    self.fns[function].node.span().start as usize
                });
                (symbol, function.is_some(), position)
            })
            .collect();
        declarations.sort_unstable_by_key(|&(_, function, position)| (!function, position));
        declarations
            .into_iter()
            .map(|(symbol, function, _)| (symbol, function))
            .collect()
    }

    pub(in crate::codegen) fn eval_reference(
        &self,
        expression: &Expression<'_>,
        depth: usize,
    ) -> bool {
        if depth >= 64 {
            return false;
        }
        let expression = unwrap(expression);
        match expression {
            Expression::Identifier(id) => {
                if let Some(symbol) = self.symbol(id) {
                    return (id.name == "eval" && self.is_realm_variable(symbol))
                        || self.eval_binding_candidate(symbol, depth);
                }
                self.unbound_name(expression) == Some("eval")
            }
            Expression::SequenceExpression(sequence) => sequence
                .expressions
                .last()
                .is_some_and(|last| self.eval_reference(last, depth + 1)),
            _ => dynamic_function::member_key(expression)
                .is_some_and(|(base, key)| self.eval_property(base, key, depth + 1)),
        }
    }

    pub(in crate::codegen) fn eval_binding_candidate(
        &self,
        symbol: SymbolId,
        depth: usize,
    ) -> bool {
        if matches!(
            self.dynamic_sources.get(&symbol),
            Some(dynamic_function::calls::Candidate::Eval)
        ) {
            return true;
        }
        match self.initializers.get(&symbol) {
            Some(
                dynamic_function::calls::Initializer::Expression(expression)
                | dynamic_function::calls::Initializer::IteratorElement(expression),
            ) => self.eval_reference(expression, depth + 1),
            Some(dynamic_function::calls::Initializer::Property(base, key)) => {
                self.eval_property(base, key, depth + 1)
            }
            None => false,
        }
    }

    fn eval_property(&self, base: &Expression<'_>, key: &str, depth: usize) -> bool {
        (key == "eval" && matches!(self.unbound_name(base), Some("globalThis" | "global")))
            || self
                .object_property_initializer(base, key, depth)
                .is_some_and(|initializer| self.eval_reference(initializer, depth + 1))
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn resolves_realm_globals(&self) -> bool {
        self.m.host_script()
            || self.m.has_eval
            || self.m.dynamic_scope.is_some()
            || self
                .m
                .linked
                .is_some_and(|linked| linked.graph.references_eval())
    }

    pub(in crate::codegen) fn reads_realm_globals(&self) -> bool {
        // A read can resolve to a property added through a realm alias.
        self.resolves_realm_globals() || self.observes_realm
    }

    pub(in crate::codegen) fn eval_global_name(&self, symbol: SymbolId) -> Option<String> {
        self.m
            .is_realm_variable(symbol)
            .then(|| self.m.scoping.symbol_name(symbol).into())
    }

    pub(in crate::codegen) fn read_eval_global(
        &mut self,
        name: &str,
        allow_missing: bool,
    ) -> String {
        let value = self.realm_get(name, allow_missing);
        self.flow.connect(
            Flow::Property(name.as_bytes().into()),
            self.value_flow(&value),
        );
        value
    }

    pub(in crate::codegen) fn assign_eval_global(&mut self, name: &str, value: &str) {
        self.store_eval_global(name, value, None);
    }

    pub(super) fn resolve_eval_global(&mut self, name: &str) -> String {
        let key = self.string(name.as_bytes());
        self.native_intrinsic_call(internal_intrinsic("eval_resolve_global"), &[key])
    }

    pub(super) fn store_eval_global(&mut self, name: &str, value: &str, reference: Option<&str>) {
        let key = self.string(name.as_bytes());
        let strict = self.bounded(
            format!(
                "{dyn_op_bool} {}",
                self.strict(),
                dyn_op_bool = crate::dyn_ops::DynOp::Bool
            ),
            5,
        );
        let mut args = vec![key, value.to_owned(), strict];
        args.extend(reference.map(str::to_owned));
        self.native_intrinsic_call(internal_intrinsic("eval_assign_global"), &args);
        self.flow.connect(
            self.value_flow(value),
            Flow::Property(name.as_bytes().into()),
        );
    }

    pub(in crate::codegen) fn define_eval_global(&mut self, name: &str, value: Option<&str>) {
        let key = self.string(name.as_bytes());
        let configurable = self.m.eval_entry.is_some() && !self.m.host_script();
        let flag = self.bounded(
            format!(
                "{dyn_op_bool} {configurable}",
                dyn_op_bool = crate::dyn_ops::DynOp::Bool
            ),
            5,
        );
        let mut args = vec![key, flag];
        if let Some(value) = value {
            args.push(value.to_owned());
            self.flow.connect(
                self.value_flow(value),
                Flow::Property(name.as_bytes().into()),
            );
        }
        self.native_intrinsic_call(internal_intrinsic("eval_define_global"), &args);
    }

    fn check_global_declaration(&mut self, symbol: SymbolId, kind: u8) {
        let key = self.string(self.m.scoping.symbol_name(symbol).as_bytes());
        let kind = self.number(f64::from(kind));
        self.native_intrinsic_call(internal_intrinsic("eval_check_global"), &[key, kind]);
    }

    fn check_global_declarations(&mut self, declarations: &[(SymbolId, bool)]) {
        for &(symbol, _) in declarations.iter().rev().filter(|(_, function)| *function) {
            self.check_global_declaration(symbol, 1);
        }
        for &(symbol, _) in declarations.iter().filter(|(_, function)| !*function) {
            self.check_global_declaration(symbol, 0);
        }
    }

    fn instantiate_global_vars(&mut self, declarations: &[(SymbolId, bool)]) {
        for &(symbol, function) in declarations {
            if !function {
                self.define_eval_global(self.m.scoping.symbol_name(symbol), None);
            }
        }
    }

    fn global_lexicals(&mut self) -> Vec<SymbolId> {
        let mut lexicals: Vec<_> = self
            .m
            .bindings
            .iter()
            .filter_map(|(&symbol, binding)| {
                matches!(binding, Binding::Global { lexical: true, .. }).then_some(symbol)
            })
            .collect();
        lexicals.sort_unstable();
        for &symbol in &lexicals {
            self.check_global_declaration(symbol, 2);
        }
        lexicals
    }

    fn instantiate_host_lexicals(&mut self, lexicals: &[SymbolId]) {
        if !self.m.host_script() {
            return;
        }
        for &symbol in lexicals {
            let key = self.string(self.m.scoping.symbol_name(symbol).as_bytes());
            let konst = self.m.scoping.symbol_flags(symbol).is_const_variable();
            let konst = self.op(format!(
                "{dyn_op_bool} {konst}",
                dyn_op_bool = crate::dyn_ops::DynOp::Bool
            ));
            self.native_intrinsic_call(internal_intrinsic("script_declare_lexical"), &[key, konst]);
        }
    }

    pub(in crate::codegen) fn global_script_body(
        &mut self,
        statements: &[Statement<'_>],
    ) -> Result<()> {
        let lexicals = self.global_lexicals();
        let declarations = self.m.realm_declarations();
        self.check_global_declarations(&declarations);
        self.instantiate_host_lexicals(&lexicals);
        self.enter_lexicals(statements);
        self.hoist_functions(statements);
        self.instantiate_global_vars(&declarations);
        self.emit_resource_scoped_statements(statements)
    }

    pub(in crate::codegen) fn save_eval_result(&mut self, value: &str) {
        if let Some(slot) = self.eval_result.clone() {
            self.line(format!(
                "{dyn_op_store} {value}, {slot}",
                dyn_op_store = crate::dyn_ops::DynOp::Store
            ));
            self.flow
                .connect(self.value_flow(value), self.value_flow(&slot));
        }
    }

    pub(in crate::codegen) fn load_eval_result(&mut self) -> Option<String> {
        let slot = self.eval_result.clone()?;
        let value = self.op(format!(
            "{dyn_op_load} {slot}",
            dyn_op_load = crate::dyn_ops::DynOp::Load
        ));
        self.flow
            .connect(self.value_flow(&slot), self.value_flow(&value));
        Some(value)
    }

    pub(in crate::codegen) fn reset_eval_result(&mut self) {
        if self.eval_result.is_some() {
            let value = self.undefined();
            self.save_eval_result(&value);
        }
    }

    pub(in crate::codegen) fn eval_body(&mut self, program: &Program<'_>) -> Result<()> {
        self.eval_result = Some(self.op(dyn_op_name!(Local).into()));
        let entry = self.m.eval_entry.as_ref().unwrap();
        if program.directives.len() > usize::from(entry.inherited_directive)
            && let Some(directive) = program.directives.last()
        {
            let value = self.string(directive.expression.value.as_bytes());
            self.save_eval_result(&value);
        } else {
            self.reset_eval_result();
        }

        let lexicals = if entry.host_script {
            self.global_lexicals()
        } else {
            vec![]
        };
        self.check_global_declarations(&entry.globals);
        self.instantiate_host_lexicals(&lexicals);
        if let Some(direct) = &entry.direct {
            for &symbol in &direct.declarations {
                self.instantiate_eval_binding(symbol);
            }
        }
        self.enter_lexicals(&program.body);
        self.hoist_functions(&program.body);
        self.instantiate_global_vars(&entry.globals);
        self.emit_resource_scoped_statements(&program.body)?;
        if !self.terminated {
            let value = self.load_eval_result().unwrap();
            self.complete(Completion::Return, Some(&value));
        }
        Ok(())
    }

    pub(in crate::codegen) fn call_eval(
        &mut self,
        call: &CallExpression<'_>,
        value: &str,
        receiver: &str,
        args: &[String],
    ) -> Result<Option<String>> {
        let Some(argument) = call.arguments.first().and_then(Argument::as_expression) else {
            return Ok(None);
        };
        if !self.m.eval_reference(&call.callee, 0) {
            return Ok(None);
        }
        let Some(Some(units)) = self.m.string_candidate(argument, 0) else {
            return Ok(None);
        };
        let direct = self.m.direct_eval_sites.get(&call.span.start);
        let Ok(source) = String::from_utf16(&units) else {
            return unsupported(call.span, "eval source containing lone surrogates");
        };
        let same = self.matches_eval(value);
        let same = self.truthy(&same);
        let same = self.guard_static_values(
            same,
            &[dynamic_function::source_arguments::StaticArgument::String(
                units,
            )],
            args,
        );
        self.guarded_value(
            &same,
            |g| g.compile_eval_script(&source, call.span, direct),
            |g| Ok(g.checked_value_call(&call.callee, value, Some(receiver), args, call.span)),
        )
        .map(Some)
    }

    pub(in crate::codegen) fn matches_eval(&mut self, value: &str) -> String {
        let original = self.native_intrinsic_call(internal_intrinsic("eval_original"), &[]);
        self.binary(BinOp::StrictEquality, value, &original)
    }

    pub(in crate::codegen) fn compile_eval_script(
        &mut self,
        source: &str,
        span: Span,
        direct: Option<&direct::DirectSite>,
    ) -> Result<String> {
        self.compile_script_source(source, span, direct, false)
    }

    pub(in crate::codegen) fn compile_script_source(
        &mut self,
        source: &str,
        span: Span,
        direct: Option<&direct::DirectSite>,
        host_script: bool,
    ) -> Result<String> {
        let original_source = source;
        let inherited_directive = direct.is_some_and(|site| site.strict || self.strict());
        let strict_source;
        let source = if inherited_directive {
            strict_source = strict_eval_source(source);
            strict_source.as_str()
        } else {
            source
        };
        let allocator = Allocator::default();
        let parsed = crate::parse::parse_as(&allocator, source, SourceType::script());
        let syntax = direct.map(|site| site.syntax(&parsed.program));
        let allowed = |message: &str, start| {
            syntax
                .as_ref()
                .is_some_and(|syntax| syntax.allows(message, start))
        };
        for diagnostic in &parsed.diagnostics {
            let token = diagnostic.labels.first().map_or(Span::default(), |label| {
                Span::new(label.offset(), label.offset() + label.len())
            });
            let message = diagnostic.to_string();
            if !allowed(&message, token.start) {
                return self.eval_syntax_error(
                    &message,
                    source,
                    token,
                    dynamic_function::SyntaxContext::Eval,
                    span,
                );
            }
        }
        if syntax
            .as_ref()
            .is_some_and(direct::EvalSyntax::forbidden_arguments)
        {
            self.throw_error("SyntaxError", "'arguments' is not allowed in class field initializer or static initialization block");
            return Ok(self.undefined());
        }
        let semantic = crate::parse::analyze(&parsed);
        for diagnostic in &semantic.diagnostics {
            let token = diagnostic.labels.first().map_or(Span::default(), |label| {
                Span::new(label.offset(), label.offset() + label.len())
            });
            let message = diagnostic.to_string();
            if !allowed(&message, token.start) {
                let context = if let [first, second] = diagnostic.labels.as_slice()
                    && message.starts_with("Identifier `")
                    && duplicate_parameters(&parsed.program, [first.offset(), second.offset()])
                {
                    dynamic_function::SyntaxContext::DuplicateParameter
                } else {
                    dynamic_function::SyntaxContext::Eval
                };
                return self.eval_syntax_error(&message, source, token, context, span);
            }
        }
        let unresolved = semantic.semantic.scoping().root_unresolved_references();
        if syntax
            .as_ref()
            .is_some_and(direct::EvalSyntax::uses_wrapper_arguments)
            && unresolved.contains_key("arguments")
            && !direct.is_some_and(|site| site.has_lexical_binding("arguments"))
        {
            return unsupported(span, "CommonJS wrapper arguments in direct eval");
        }
        let commonjs_environment = direct.is_some()
            && (self.m.is_commonjs()
                || self.m.commonjs_goal
                || self
                    .m
                    .eval_entry
                    .as_ref()
                    .is_some_and(|entry| entry.commonjs_environment));
        if let Some(site) = direct.filter(|_| commonjs_environment) {
            for &name in graph::commonjs::PARAMS {
                if unresolved.contains_key(name) && !site.has_lexical_binding(name) {
                    return unsupported(
                        span,
                        &format!("CommonJS wrapper binding `{name}` in direct eval"),
                    );
                }
            }
        }
        let mut scoping = semantic.semantic.into_scoping();
        let mut legacy = annex_b::prepare(&parsed.program, &scoping);
        let realm_variables = direct.is_none()
            || (self.idx == 0
                && (self.m.script_goal
                    || self
                        .m
                        .eval_entry
                        .as_ref()
                        .is_some_and(|entry| entry.realm_variables)));
        let mut entry = EvalEntry {
            realm_variables,
            host_script,
            inherited_directive,
            commonjs_environment,
            ..EvalEntry::default()
        };
        if !host_script && self.m.tracks_stack_sites {
            let added_bytes = if inherited_directive {
                STRICT_EVAL_DIRECTIVE.len() + usize::from(original_source.starts_with("#!"))
            } else {
                0
            };
            entry.stack_location = self.eval_stack_location(
                span,
                original_source,
                &parsed.program,
                added_bytes,
                direct.is_none(),
            );
        }
        if let Some(direct) = direct {
            let inherit_names = contains_direct_eval(&parsed.program);
            let mut nested_vars = Default::default();
            if inherit_names && !inherited_directive && !realm_variables {
                variables::nested_var_names(
                    &parsed.program,
                    &mut nested_vars,
                    &scoping,
                    &direct.source_candidates(self.m),
                    0,
                );
            }
            let eval_scoping = legacy
                .as_mut()
                .map_or(&mut scoping, |legacy| &mut legacy.scoping);
            let Some(prepared) = direct::DirectEntry::prepare(
                self,
                direct,
                eval_scoping,
                span,
                realm_variables,
                &syntax.as_ref().unwrap().private_names,
                (inherit_names, nested_vars),
            )?
            else {
                return Ok(self.undefined());
            };
            entry.direct = Some(prepared);
        }
        let site = self.flow.dynamic_site.unwrap_or(span);
        let scope = if host_script {
            Default::default()
        } else {
            self.m.dynamic_scope()
        };
        let tracks_stack_sites = entry.stack_location.is_some();
        let mut module = closures::analyze_program(
            &parsed.program,
            &scoping,
            None,
            legacy.as_ref(),
            self.m.locations.generated(site, "eval"),
            Some(&entry),
            tracks_stack_sites,
        )
        .map_err(|error| CompileError {
            span: site,
            ..error
        })?;
        if let Some(direct) = &entry.direct {
            direct.prepare_module(&mut module);
        }
        module.eval_entry = Some(entry);
        module.test262_host = self.m.test262_host;
        let globals = module.realm_declarations();
        for &(sym, _) in &globals {
            let name = module.scoping.symbol_name(sym);
            if scope.globals.contains_key(name) {
                self.throw_error(
                    "SyntaxError",
                    &format!("Identifier '{name}' has already been declared"),
                );
                return Ok(self.undefined());
            }
        }
        module.eval_entry.as_mut().unwrap().globals = globals;
        module.dynamic_scope = Some(scope);
        module.script_goal = false;
        module.function_base = self.flow.add_functions(module.arities());
        for info in &mut module.fns {
            info.symbol = format!("tsjs_eval.{}.{}", module.function_base, info.symbol);
        }
        let previous = self.flow.dynamic_site.replace(site);
        let emitted = (0..module.fns.len()).try_for_each(|idx| {
            let ir = module.emit_fn(idx, &parsed.program, self.flow, true)?;
            self.flow.dynamic_functions.push_str(&ir);
            Ok::<_, CompileError>(())
        });
        self.flow.dynamic_site = previous;
        emitted.map_err(|error| CompileError {
            span: site,
            ..error
        })?;

        let symbol = &module.fns[0].symbol;
        let (operands, types) =
            if let Some(direct) = module.eval_entry.as_ref().unwrap().direct.as_ref() {
                direct.operands(&module.fns[0], self, module.function_base, site)?
            } else {
                (vec![], vec![])
            };
        let call = format!(
            "func.call @{symbol}({}) : ({}) -> !dyn.value",
            operands.join(", "),
            types.join(", ")
        );
        let value = if tracks_stack_sites {
            self.scoped_eval_call(call, span, direct.is_none())
        } else {
            self.op(call)
        };
        self.check_call(&value, Some(module.function_base), "", Some(&[]), span);
        Ok(value)
    }

    fn eval_syntax_error(
        &mut self,
        diagnostic: &str,
        source: &str,
        token: Span,
        context: dynamic_function::SyntaxContext,
        span: Span,
    ) -> Result<String> {
        let Some(message) = dynamic_function::syntax_message(diagnostic, source, token, context)
        else {
            return unsupported(span, &format!("eval syntax diagnostic: {diagnostic}"));
        };
        self.throw_error("SyntaxError", &message);
        Ok(self.undefined())
    }
}
