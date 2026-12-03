//! Class scopes and initializer entries for closure capture analysis.

use super::*;

mod method_source;

pub(super) struct ClassScope<'a> {
    pub(super) source_name: Option<SymbolId>,
    pub(super) name: SymbolId,
    pub(super) brand: SymbolId,
    pub(super) private_names: HashSet<&'a str>,
}

impl<'a> Collector<'a, '_> {
    pub(super) fn record_stack_accessor(
        &mut self,
        key: &PropertyKey<'_>,
        span: Span,
        prefix: Option<&str>,
    ) {
        if let Some(prefix) = prefix
            && let Some(name) = key.static_name()
        {
            self.closures.accessor_names.insert(
                span.start,
                [prefix.as_bytes(), b" ", name.as_js_str().as_bytes()].concat(),
            );
        }
    }

    fn class_binding(&mut self) -> SymbolId {
        let binding =
            SymbolId::new(self.scoping.symbols_len() + self.closures.classes.bindings.len());
        self.closures.classes.bindings.push((binding, self.owner));
        binding
    }

    fn push_initializer(&mut self, node: FunctionNode<'a>, scope: ScopeId) -> usize {
        let index = self.fns.len();
        self.closures.expressions.insert(node.span().start, index);
        self.fns.push(FnInfo {
            node,
            scope,
            parent: self.owner,
            symbol: format!("tsjs_class_init.{index}"),
            name: "",
            declaration: false,
            block_declaration: false,
            self_name: None,
            captures: vec![],
            uses_this: false,
            uses_arguments: false,
            arguments_var: None,
            separate_parameters: Vec::new(),
            method_source: None,
            class: ClassContext::default(),
        });
        std::mem::replace(&mut self.owner, index)
    }

    pub(super) fn collect_class(&mut self, class: &Class<'a>) {
        let class = self.alloc(class);
        let source_name = class.id.as_ref().and_then(|id| id.symbol_id.get());
        if let Some(sym) = source_name {
            if class.is_declaration() {
                self.closures.decl_ends.insert(sym, class.span.end);
            } else {
                self.class_expression_names.insert(sym);
            }
        }
        let name = self.class_binding();
        let brand = self.class_binding();
        self.closures
            .classes
            .scopes
            .insert(class.span.start, (name, brand));
        self.class_stack.push(ClassScope {
            source_name,
            name,
            brand,
            private_names: HashSet::new(),
        });
        self.scopes.push(class.scope_id.get().unwrap());
        if let Some(heritage) = &class.heritage {
            self.visit_expression(&heritage.expression);
        }
        let scope = self.class_stack.last_mut().unwrap();
        for element in &class.body.body {
            let key = match element {
                ClassElement::MethodDefinition(m) => Some(&m.key),
                ClassElement::PropertyDefinition(p) => Some(&p.key),
                _ => None,
            };
            if let Some(PropertyKey::PrivateIdentifier(id)) = key {
                scope.private_names.insert(id.name.as_str());
            }
        }
        for element in &class.body.body {
            match element {
                ClassElement::MethodDefinition(m) if m.value.body.is_some() => {
                    if m.key.is_computed() {
                        self.visit_property_key(&m.key);
                    }
                    let source = method_source::source_span(m, self.program);
                    self.method_sources.insert(m.value.span.start, source);
                    let prefix = match m.kind {
                        MethodDefinitionKind::Get => Some("get"),
                        MethodDefinitionKind::Set => Some("set"),
                        _ => None,
                    };
                    self.record_stack_accessor(&m.key, m.value.span, prefix);
                    if m.kind == MethodDefinitionKind::Constructor {
                        self.class_methods.insert(
                            m.value.span.start,
                            ClassContext {
                                derived: class.heritage.is_some(),
                                ..Default::default()
                            },
                        );
                    }
                    self.visit_function(&m.value, m.kind.scope_flags());
                }
                ClassElement::PropertyDefinition(p) if !p.declare && !p.r#type.is_abstract() => {
                    if p.key.is_computed() {
                        self.visit_property_key(&p.key);
                    }
                    if let Some(value) = &p.value {
                        let parent = self.push_initializer(
                            FunctionNode::Field(p),
                            class.scope_id.get().unwrap(),
                        );
                        self.visit_expression(value);
                        self.owner = parent;
                    }
                }
                ClassElement::StaticBlock(block) => {
                    self.scopes.push(block.scope_id.get().unwrap());
                    let parent = self.push_initializer(
                        FunctionNode::StaticBlock(block),
                        block.scope_id.get().unwrap(),
                    );
                    self.mark_direct(&block.body);
                    self.visit_statements(&block.body);
                    self.owner = parent;
                    self.scopes.pop();
                }
                _ => {}
            }
        }
        self.class_stack.pop();
        self.scopes.pop();
    }

    pub(super) fn record_private_identifier(&mut self, id: &PrivateIdentifier<'a>) {
        let brand = self
            .class_stack
            .iter()
            .rev()
            .find(|scope| scope.private_names.contains(id.name.as_str()))
            .map(|scope| scope.brand)
            .or_else(|| self.external_privates.get(id.name.as_str()).copied());
        if let Some(brand) = brand {
            self.closures.classes.private.insert(id.span.start, brand);
            self.uses.push((self.owner, brand, Use::Value));
        }
    }
}
