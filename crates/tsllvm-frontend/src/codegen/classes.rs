//! Class evaluation and lexical function state used by native constructors.

use super::*;

#[derive(Clone, Copy, Default)]
pub(super) struct ClassContext {
    pub(super) derived: bool,
    pub(super) home: bool,
    pub(super) new_target: bool,
    pub(super) super_call: bool,
}

#[derive(Default)]
pub(super) struct Classes {
    pub(super) scopes: HashMap<u32, (SymbolId, SymbolId)>,
    pub(super) bindings: Vec<(SymbolId, usize)>,
    pub(super) names: HashMap<u32, SymbolId>,
    pub(super) private: HashMap<u32, SymbolId>,
}

#[derive(Clone, Copy)]
enum ReferenceKind {
    Ordinary,
    Private,
    Super,
}

pub(super) struct PropertyReference {
    kind: ReferenceKind,
    pub(super) receiver: String,
    key: String,
    base: String,
    stack_site: Span,
}

impl FnInfo<'_> {
    pub(super) fn uses_self(&self) -> bool {
        !self.captures.is_empty() || self.needs_function_object()
    }

    pub(super) fn needs_function_object(&self) -> bool {
        self.is_generator()
            || self.self_name.is_some()
            || self.captures_this()
            || self.captures_arguments()
            || self.owns_arguments()
            || self.class.home
            || self.class.super_call
            || (self.lexical_function() && self.class.new_target)
    }

    pub(super) fn lexical_function(&self) -> bool {
        matches!(self.node, FunctionNode::Arrow(_))
    }
}

impl Module<'_, '_> {
    pub(super) fn receiver_is_cell(&self, mut idx: usize) -> bool {
        while self.fns[idx].lexical_function() {
            idx = self.fns[idx].parent;
        }
        self.fns[idx].class.derived
    }
}

impl FnGen<'_, '_, '_> {
    pub(super) fn emit_class_context(&mut self) {
        if self.idx == 0
            && self
                .m
                .eval_entry
                .as_ref()
                .is_some_and(|entry| entry.direct.is_some())
        {
            return;
        }
        let f = &self.m.fns[self.idx];
        let mut capture = f.captures.len()
            + usize::from(f.captures_this())
            + usize::from(self.m.is_commonjs())
            + usize::from(f.captures_arguments());
        if f.lexical_function() {
            for (used, variable) in [
                (f.class.home, "%home"),
                (f.class.new_target, "%new_target"),
                (f.class.super_call, "%ctor"),
            ] {
                if used {
                    self.line(format!(
                        "{variable} = {dyn_op_capture} %self, {capture} : !dyn.value",
                        dyn_op_capture = crate::dyn_ops::DynOp::Capture
                    ));
                    capture += 1;
                }
            }
        } else {
            if f.class.derived {
                let hole = self.hole();
                self.line(format!(
                    "%lexthis = {dyn_op_cell} {hole}",
                    dyn_op_cell = crate::dyn_ops::DynOp::Cell
                ));
            }
            if f.class.home {
                self.line(concat!("%home = ", dyn_op_name!(HomeGet), " %self").into());
            }
        }
    }

    pub(super) fn this_value(&mut self, _: Span) -> Result<String> {
        if self.m.receiver_is_cell(self.idx) {
            let value = self.op(concat!(dyn_op_name!(Load), " %lexthis").into());
            return Ok(self.checked_object_op(format!(
                "{dyn_op_constructor_this} {value}",
                dyn_op_constructor_this = crate::dyn_ops::DynOp::ConstructorThis
            )));
        }
        Ok("%receiver".into())
    }

    pub(super) fn constructor_value(&self) -> &'static str {
        if self.m.fns[self.idx].lexical_function()
            || self.idx == 0
                && self
                    .m
                    .eval_entry
                    .as_ref()
                    .is_some_and(|entry| entry.direct.is_some())
        {
            "%ctor"
        } else {
            "%self"
        }
    }

    pub(super) fn super_call(&mut self, call: &CallExpression<'_>) -> Result<String> {
        if !self.m.receiver_is_cell(self.idx) {
            return unsupported(call.span, "`super()` outside a derived constructor");
        }
        let constructor = self.constructor_value();
        let base = self.op(format!(
            "{dyn_op_home_base} {constructor}",
            dyn_op_home_base = crate::dyn_ops::DynOp::HomeBase
        ));
        if has_spread(&call.arguments) {
            let list = self.spread_arguments(&call.arguments)?;
            return Ok(self.checked_object_op(format!(
                "{dyn_op_super_spread} {base}, {constructor}, %new_target, %lexthis, {list}",
                dyn_op_super_spread = crate::dyn_ops::DynOp::SuperSpread
            )));
        }
        let args = self.call_arguments(&call.arguments)?;
        Ok(self.checked_object_op(format!(
            "{dyn_op_super_call} {base}, {constructor}, %new_target, %lexthis({})",
            args.join(", "),
            dyn_op_super_call = crate::dyn_ops::DynOp::SuperCall
        )))
    }

    pub(super) fn class_decl(&mut self, class: &Class<'_>) -> Result<()> {
        let name = class.id.as_ref().ok_or_else(|| CompileError {
            span: class.span,
            message: "not supported yet: anonymous class declaration".into(),
        })?;
        let value = self.class_value(class, "")?;
        self.store_binding(name.symbol_id.get().expect("semantic ran"), &value);
        Ok(())
    }

    fn class_key(&mut self, key: &PropertyKey<'_>) -> Result<String> {
        if let PropertyKey::PrivateIdentifier(id) = key {
            return Ok(self.string(format!("#{}", id.name).as_bytes()));
        }
        self.static_or_computed_key(key)
    }

    pub(super) fn class_value(&mut self, class: &Class<'_>, inferred: &str) -> Result<String> {
        let name = self.string(
            class
                .id
                .as_ref()
                .map_or(inferred, |id| id.name.as_str())
                .as_bytes(),
        );
        self.named_class_value(class, &name)
    }

    pub(super) fn named_class_value(&mut self, class: &Class<'_>, name: &str) -> Result<String> {
        if class.declare || !class.decorators.is_empty() {
            return unsupported(class.span, "ambient or decorated classes");
        }
        let (inner, brand) = self.m.closures.classes.scopes[&class.span.start];
        for binding in [inner, brand] {
            if self.m.bindings.contains_key(&binding) {
                let hole = self.hole();
                self.open_cell(binding, &hole);
            }
        }

        self.strict_class += 1;
        let result = self.class_elements(class, name, inner, brand);
        self.strict_class -= 1;
        result
    }

    fn class_elements(
        &mut self,
        class: &Class<'_>,
        name: &str,
        inner: SymbolId,
        brand: SymbolId,
    ) -> Result<String> {
        let heritage = match &class.heritage {
            Some(parent) => self.expr(&parent.expression)?,
            None => self.hole(),
        };
        let parent = self.checked_object_op(format!(
            "{dyn_op_class_parent} {heritage}",
            dyn_op_class_parent = crate::dyn_ops::DynOp::ClassParent
        ));
        let body = class.body.body.iter().find_map(|element| match element {
            ClassElement::MethodDefinition(method)
                if method.kind == MethodDefinitionKind::Constructor
                    && method.value.body.is_some() =>
            {
                Some(self.m.closures.expressions[&method.value.span.start])
            }
            _ => None,
        });
        let entry = match body {
            Some(target) => self.make_closure(target, ""),
            None => self.undefined(),
        };
        let source = self
            .string(&self.m.source.as_bytes()[class.span.start as usize..class.span.end as usize]);
        let value = self.op(format!(
            "{dyn_op_class_create} {entry}, {name}, {source}, {heritage}, {parent}",
            dyn_op_class_create = crate::dyn_ops::DynOp::ClassCreate
        ));
        if self.m.bindings.contains_key(&brand) {
            self.store_binding(brand, &value);
        }
        if let Some(target) = body {
            self.flow.seed(
                self.value_flow(&value),
                Fact::Function(self.function_id(target)),
            );
        }
        self.flow.new_object(self.value_flow(&value));
        let prototype = self.op(format!(
            "{dyn_op_class_prototype} {value}",
            dyn_op_class_prototype = crate::dyn_ops::DynOp::ClassPrototype
        ));
        let mut static_initializers = Vec::new();
        for element in &class.body.body {
            match element {
                ClassElement::MethodDefinition(method) => {
                    if method.kind == MethodDefinitionKind::Constructor
                        || method.value.body.is_none()
                    {
                        continue;
                    }
                    if !method.decorators.is_empty() {
                        return unsupported(method.span, "class method decorators");
                    }
                    let key = self.class_key(&method.key)?;
                    let private = matches!(method.key, PropertyKey::PrivateIdentifier(_));
                    let target = self.m.closures.expressions[&method.value.span.start];
                    let function = self.make_closure(target, "");
                    let home = if method.r#static { &value } else { &prototype };
                    let kind = match method.kind {
                        MethodDefinitionKind::Get => 2,
                        MethodDefinitionKind::Set => 3,
                        _ => 0,
                    };
                    if kind != 3 {
                        let name = self.constant_strings.get(&key).map(Vec::as_slice);
                        if kind == 2
                            && method.r#static
                            && !private
                            && name.is_none_or(|name| name == b"name")
                        {
                            self.flow.connect(
                                Flow::Exception(self.function_id(target), None),
                                Flow::ClassInspection,
                            );
                        }
                        let flow = if kind == 2 {
                            Flow::Result(self.function_id(target))
                        } else {
                            self.value_flow(&function)
                        };
                        self.flow.write_property(
                            if private { None } else { name },
                            Some(self.value_flow(home)),
                            flow,
                        );
                    }
                    let mode = kind | (u8::from(private) << 2) | (u8::from(method.r#static) << 3);
                    self.checked_object_op(format!(
                        "{dyn_op_class_method} {value}, {home}, {key}, {function}, {mode}",
                        dyn_op_class_method = crate::dyn_ops::DynOp::ClassMethod
                    ));
                }
                ClassElement::PropertyDefinition(field) => {
                    if field.declare || field.r#type.is_abstract() {
                        continue;
                    }
                    if !field.decorators.is_empty() {
                        return unsupported(field.span, "class field decorators");
                    }
                    let key = self.class_key(&field.key)?;
                    if field.r#static && field.key.is_computed() {
                        self.checked_object_op(format!(
                            "{dyn_op_class_static_key} {key}",
                            dyn_op_class_static_key = crate::dyn_ops::DynOp::ClassStaticKey
                        ));
                    }
                    let private = matches!(field.key, PropertyKey::PrivateIdentifier(_));
                    let literal = field.value.as_ref().filter(|value| {
                        !field.r#static
                            && !private
                            && matches!(
                                unwrap(value),
                                Expression::NumericLiteral(_)
                                    | Expression::BooleanLiteral(_)
                                    | Expression::NullLiteral(_)
                                    | Expression::StringLiteral(_)
                            )
                    });
                    let initializer = if let Some(literal) = literal {
                        let initializer = self.expr(literal)?;
                        self.flow.write_property(
                            self.constant_strings.get(&key).map(Vec::as_slice),
                            None,
                            self.value_flow(&initializer),
                        );
                        initializer
                    } else if let Some(target) = self.m.closures.expressions.get(&field.span.start)
                    {
                        let initializer = self.make_closure(*target, "");
                        let name = self.constant_strings.get(&key).map(Vec::as_slice);
                        self.flow.write_property(
                            if private { None } else { name },
                            None,
                            Flow::Result(self.function_id(*target)),
                        );
                        initializer
                    } else {
                        self.undefined()
                    };
                    if field.r#static {
                        static_initializers.push((key, initializer, u8::from(private)));
                    } else {
                        let mode = u8::from(private) | (u8::from(literal.is_some()) << 1);
                        self.op(format!(
                            "{dyn_op_class_field} {value}, {key}, {initializer}, {mode}",
                            dyn_op_class_field = crate::dyn_ops::DynOp::ClassField
                        ));
                    }
                }
                ClassElement::StaticBlock(block) => {
                    let initializer =
                        self.make_closure(self.m.closures.expressions[&block.span.start], "");
                    let key = self.undefined();
                    static_initializers.push((key, initializer, 2));
                }
                ClassElement::TSIndexSignature(_) => {}
                ClassElement::AccessorProperty(prop) => {
                    return unsupported(prop.span, "class auto-accessors");
                }
            }
        }
        if self.m.bindings.contains_key(&inner) {
            self.store_binding(inner, &value);
        }
        for (key, init, mode) in static_initializers {
            self.checked_object_op(format!(
                "{dyn_op_class_static} {value}, {key}, {init}, {mode}",
                dyn_op_class_static = crate::dyn_ops::DynOp::ClassStatic
            ));
        }
        Ok(value)
    }

    pub(super) fn field_initializer(&mut self, expression: &Expression<'_>) -> Result<String> {
        match unwrap(expression) {
            Expression::ClassExpression(class) if class.id.is_none() => {
                self.named_class_value(class, "%field_key")
            }
            e @ Expression::ArrowFunctionExpression(_) => Ok(self.named_field_function(e)),
            e @ Expression::FunctionExpression(function) if function.id.is_none() => {
                Ok(self.named_field_function(e))
            }
            _ => self.expr(expression),
        }
    }

    fn named_field_function(&mut self, expression: &Expression<'_>) -> String {
        let target = self.m.closures.expressions[&expression.span().start];
        let closure = self.make_closure(target, "");
        let value = self.op(format!(
            "{dyn_op_function_set_name} {closure}, %field_key",
            dyn_op_function_set_name = crate::dyn_ops::DynOp::FunctionSetName
        ));
        self.flow
            .connect(self.value_flow(&closure), self.value_flow(&value));
        value
    }

    pub(super) fn super_reference(
        &mut self,
        span: Span,
        computed: Option<&Expression<'_>>,
        name: &[u8],
    ) -> Result<PropertyReference> {
        if !self.m.fns[self.idx].class.home {
            return unsupported(span, "`super` property access without a home object");
        }
        let receiver = self.this_value(span)?;
        let key = match computed {
            Some(expr) => self.expr(expr)?,
            None => self.string(name),
        };
        let base = self.op(concat!(dyn_op_name!(HomeBase), " %home").into());
        Ok(PropertyReference {
            kind: ReferenceKind::Super,
            receiver,
            key,
            base,
            stack_site: computed.map_or(span, GetSpan::span),
        })
    }

    pub(super) fn member_reference_at(
        &mut self,
        member: &MemberExpression<'_>,
        receiver: String,
    ) -> Result<PropertyReference> {
        let (key, stack_site) = match member {
            MemberExpression::StaticMemberExpression(member) => (
                self.string(member.property.name.as_js_str().as_bytes()),
                member.property.span,
            ),
            MemberExpression::ComputedMemberExpression(member) => {
                (self.expr(&member.expression)?, member.expression.span())
            }
            MemberExpression::PrivateFieldExpression(member) => {
                let (base, key) = self.private_key(&member.field)?;
                return Ok(PropertyReference {
                    kind: ReferenceKind::Private,
                    receiver,
                    key,
                    base,
                    stack_site: member.field.span,
                });
            }
        };
        Ok(PropertyReference {
            kind: ReferenceKind::Ordinary,
            receiver,
            key,
            base: String::new(),
            stack_site,
        })
    }

    fn private_key(&mut self, id: &PrivateIdentifier<'_>) -> Result<(String, String)> {
        let Some(&binding) = self.m.closures.classes.private.get(&id.span.start) else {
            return unsupported(id.span, "unresolved private class name");
        };
        let base = self.load_binding(binding);
        let key = self.string(format!("#{}", id.name).as_bytes());
        Ok((base, key))
    }

    pub(super) fn private_in(&mut self, expr: &PrivateInExpression<'_>) -> Result<String> {
        let value = self.expr(&expr.right)?;
        let (base, key) = self.private_key(&expr.left)?;
        Ok(self.checked_object_op(format!(
            "{dyn_op_private_has} {value}, {base}, {key}",
            dyn_op_private_has = crate::dyn_ops::DynOp::PrivateHas
        )))
    }

    pub(super) fn get_call_reference(
        &mut self,
        reference: &PropertyReference,
        span: Span,
    ) -> (String, Option<usize>) {
        if !matches!(reference.kind, ReferenceKind::Ordinary) {
            return (self.get_reference(reference, span), None);
        }
        let intrinsic = self
            .constant_strings
            .get(&reference.key)
            .and_then(|name| crate::intrinsic_registry::array_intrinsic(name));
        let value = self.object_get_for_call(
            &reference.receiver,
            &reference.key,
            span,
            reference.stack_site,
            intrinsic,
        );
        (value, intrinsic)
    }

    pub(super) fn get_reference(&mut self, r: &PropertyReference, span: Span) -> String {
        let PropertyReference {
            kind,
            receiver,
            key,
            base,
            stack_site,
        } = r;
        let op = match kind {
            ReferenceKind::Ordinary => {
                return self.object_get_for_call(receiver, key, span, *stack_site, None);
            }
            ReferenceKind::Private => dyn_op_name!(PrivateGet),
            ReferenceKind::Super => dyn_op_name!(SuperGet),
        };
        let result = self.scoped_site_op(format!("{op} {receiver}, {base}, {key}"), *stack_site);
        self.check_builtin_exception(&result);
        self.flow
            .read_property(None, self.value_flow(receiver), self.value_flow(&result));
        result
    }

    pub(super) fn set_reference(&mut self, r: &PropertyReference, value: &str) -> String {
        let PropertyReference {
            kind,
            receiver,
            key,
            base,
            ..
        } = r;
        let strict = u8::from(self.strict());
        let op = match kind {
            ReferenceKind::Ordinary => return self.object_set(receiver, key, value),
            ReferenceKind::Private => format!(
                "{dyn_op_private_set} {receiver}, {base}, {key}, {value}",
                dyn_op_private_set = crate::dyn_ops::DynOp::PrivateSet
            ),
            ReferenceKind::Super => {
                format!(
                    "{dyn_op_super_set} {receiver}, {base}, {key}, {value}, {strict}",
                    dyn_op_super_set = crate::dyn_ops::DynOp::SuperSet
                )
            }
        };
        self.flow.write_property(
            None,
            Some(self.value_flow(receiver)),
            self.value_flow(value),
        );
        self.checked_object_op(op)
    }

    pub(super) fn delete_reference(&mut self, r: &PropertyReference) -> String {
        let PropertyReference {
            kind,
            receiver,
            key,
            ..
        } = r;
        let strict = u8::from(self.strict());
        match kind {
            ReferenceKind::Ordinary => self.checked_object_op(format!(
                "{dyn_op_object_delete} {receiver}, {key}, {strict}",
                dyn_op_object_delete = crate::dyn_ops::DynOp::ObjectDelete
            )),
            ReferenceKind::Super => self.checked_object_op(format!(
                "{dyn_op_super_delete} {key}",
                dyn_op_super_delete = crate::dyn_ops::DynOp::SuperDelete
            )),
            ReferenceKind::Private => unreachable!("private deletion is an early error"),
        }
    }
}
