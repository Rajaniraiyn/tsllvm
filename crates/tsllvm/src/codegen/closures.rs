use std::collections::{HashMap, HashSet};

use oxc_ast_visit::{Visit, walk};
use oxc_syntax::scope::{ScopeFlags, ScopeId};

use super::*;

#[derive(Clone, Copy)]
pub(super) enum FunctionNode<'a> {
    Script,
    Field(&'a PropertyDefinition<'a>),
    StaticBlock(&'a StaticBlock<'a>),
    Ordinary(&'a Function<'a>),
    Arrow(&'a ArrowFunctionExpression<'a>),
}

impl<'a> FunctionNode<'a> {
    pub(super) fn params(self) -> Option<&'a FormalParameters<'a>> {
        match self {
            Self::Script | Self::Field(_) | Self::StaticBlock(_) => None,
            Self::Ordinary(f) => Some(&f.params),
            Self::Arrow(f) => Some(&f.params),
        }
    }

    pub(super) fn span(self) -> Span {
        match self {
            Self::Script => unreachable!(),
            Self::Field(f) => f.span,
            Self::StaticBlock(b) => b.span,
            Self::Ordinary(f) => f.span,
            Self::Arrow(f) => f.span,
        }
    }
}

pub(super) struct FnInfo<'a> {
    pub(super) node: FunctionNode<'a>,
    pub(super) scope: ScopeId,
    pub(super) symbol: String,
    pub(super) name: &'a str,
    pub(super) parent: usize,
    pub(super) declaration: bool,
    pub(super) self_name: Option<SymbolId>,
    pub(super) captures: Vec<SymbolId>,
    pub(super) uses_this: bool,
    pub(super) method_source: Option<Span>,
    pub(super) class: ClassContext,
}

#[derive(Default)]
pub(super) struct Closures {
    pub(super) declarations: HashMap<SymbolId, usize>,
    pub(super) expressions: HashMap<u32, usize>,
    pub(super) materialized: HashSet<usize>,
    pub(super) cells: HashSet<SymbolId>,
    pub(super) decl_ends: HashMap<SymbolId, u32>,
    pub(super) self_names: HashMap<SymbolId, usize>,
    pub(super) classes: Classes,
}

#[derive(Clone, Copy)]
enum Use {
    Value,
    Call,
    Typeof,
}

struct Collector<'a, 's> {
    scoping: &'s Scoping,
    fns: Vec<FnInfo<'a>>,
    closures: Closures,
    owner: usize,
    uses: Vec<(usize, SymbolId, Use)>,
    direct_decls: HashSet<u32>,
    direct_vars: HashSet<u32>,
    var_inits: HashMap<SymbolId, (u32, bool)>,
    erased_scopes: HashSet<ScopeId>,
    error: Result<()>,
    method_sources: HashMap<u32, Span>,
    class_stack: Vec<ClassScope<'a>>,
    class_methods: HashMap<u32, ClassContext>,
    class_expression_names: HashSet<SymbolId>,
}

pub(super) fn analyze<'a, 's>(
    program: &'a Program<'a>,
    scoping: &'s Scoping,
    linked: Option<&'s Linked<'s>>,
) -> Result<Module<'a, 's>> {
    let root = program.scope_id.get().expect("semantic ran");
    let mut c = Collector {
        scoping,
        fns: vec![FnInfo {
            node: FunctionNode::Script,
            scope: root,
            symbol: linked.map_or_else(|| "tsjs_main".into(), |m| format!("mod{}.eval", m.id)),
            name: "",
            parent: 0,
            declaration: false,
            self_name: None,
            captures: vec![],
            uses_this: false,
            method_source: None,
            class: ClassContext::default(),
        }],
        closures: Closures::default(),
        owner: 0,
        uses: vec![],
        direct_decls: HashSet::new(),
        direct_vars: HashSet::new(),
        var_inits: HashMap::new(),
        erased_scopes: HashSet::new(),
        error: Ok(()),
        method_sources: HashMap::new(),
        class_stack: vec![],
        class_methods: HashMap::new(),
        class_expression_names: HashSet::new(),
    };
    c.mark_direct(&program.body);
    c.visit_program(program);
    c.error?;
    let owners: HashMap<_, _> = c
        .fns
        .iter()
        .enumerate()
        .filter(|(_, f)| !matches!(f.node, FunctionNode::Field(_)))
        .map(|(i, f)| (f.scope, i))
        .collect();
    let mut m = Module {
        scoping,
        source: program.source_text,
        fns: c.fns,
        bindings: HashMap::new(),
        globals: vec![],
        closures: c.closures,
        hints: Default::default(),
        linked,
        function_base: 0,
    };

    for &(sym, owner) in &m.closures.classes.bindings {
        m.bindings.insert(sym, Binding::ClassName { owner });
        m.closures.cells.insert(sym);
    }
    for sym in scoping.symbol_ids() {
        let flags = scoping.symbol_flags(sym);
        let declaration = m.closures.declarations.get(&sym).copied();
        if declaration.is_some() && flags.is_variable() {
            return unsupported(
                scoping.symbol_span(sym),
                "a variable with the same name as a function declaration",
            );
        }
        if let Some(&owner) = m.closures.self_names.get(&sym) {
            m.bindings.insert(sym, Binding::SelfName { owner });
            continue;
        }
        if declaration.is_none()
            && (flags.is_function() || (!flags.is_variable() && !flags.is_class()))
        {
            continue;
        }
        if flags.is_class() && c.class_expression_names.contains(&sym) {
            continue;
        }
        let owner_scope = scoping
            .scope_ancestors(scoping.symbol_scope_id(sym))
            .find(|&s| {
                let flags = scoping.scope_flags(s);
                owners.contains_key(&s) || flags.is_function() || flags.is_top()
            })
            .expect("script or function");
        if c.erased_scopes.contains(&owner_scope) {
            continue;
        }
        let Some(&owner) = owners.get(&owner_scope) else {
            return unsupported(scoping.symbol_span(sym), "bindings in unsupported syntax");
        };
        let lexical = declaration.is_none()
            && (flags.is_block_scoped()
                || flags.is_const_variable()
                || flags.is_catch_variable()
                || flags.is_class());
        let konst = flags.is_const_variable();
        let decl_end = if flags.is_catch_variable() {
            scoping.symbol_span(sym).end
        } else {
            m.closures.decl_ends.get(&sym).copied().unwrap_or(u32::MAX)
        };
        let b = if owner == 0
            && scoping.symbol_scope_id(sym) == root
            && linked.is_none_or(|m| !m.graph.is_commonjs(m.id))
        {
            Binding::Global {
                name: linked.map_or_else(
                    || format!("g_{}_{}", sanitize(scoping.symbol_name(sym)), sym.index()),
                    |module| crate::modules::global_name(module.id, sym),
                ),
                lexical,
                konst,
                decl_end,
            }
        } else {
            Binding::Local {
                owner,
                lexical,
                konst,
                decl_end,
            }
        };
        m.bindings.insert(sym, b);
    }

    // A direct call to a capturing declaration passes its function object as
    // the hidden environment argument. Such a call can itself make its caller
    // capture a declaration, so propagate until no new captures are found.
    loop {
        let mut changed = false;
        for &(user, sym, usage) in &c.uses {
            if let Some(&target) = m.closures.declarations.get(&sym) {
                if !scoping.symbol_is_mutated(sym) {
                    match usage {
                        Use::Typeof => continue,
                        Use::Call
                            if user == target
                                || (m.fns[target].captures.is_empty() && !m.is_commonjs()) =>
                        {
                            continue;
                        }
                        _ => {}
                    }
                }
                m.closures.materialized.insert(target);
            }
            let Some(owner) = m.bindings.get(&sym).and_then(Binding::owner) else {
                continue;
            };
            let mut child = user;
            while child != owner {
                debug_assert_ne!(child, 0, "resolved local must be in an enclosing function");
                if !m.fns[child].captures.contains(&sym) {
                    m.fns[child].captures.push(sym);
                    changed = true;
                }
                let creator = &m.fns[child];
                if creator.parent == owner
                    && !m.closures.self_names.contains_key(&sym)
                    && !matches!(m.bindings[&sym], Binding::ClassName { .. })
                {
                    let start = if creator.declaration {
                        0
                    } else {
                        creator.node.span().start
                    };
                    let uninitialized = match &m.bindings[&sym] {
                        Binding::Local {
                            lexical: true,
                            decl_end,
                            ..
                        } => start < *decl_end,
                        _ => c
                            .var_inits
                            .get(&sym)
                            .is_some_and(|&(end, direct)| !direct || start < end),
                    };
                    if scoping.symbol_is_mutated(sym)
                        || uninitialized
                        || (creator.declaration && m.closures.declarations.contains_key(&sym))
                    {
                        m.closures.cells.insert(sym);
                    }
                }
                child = creator.parent;
            }
        }
        if !changed {
            break;
        }
    }

    for f in &mut m.fns {
        f.captures.sort_by_key(|sym| sym.index());
    }
    if let Some(linked) = linked {
        for f in m.fns.iter_mut().skip(1) {
            f.symbol = format!("mod{}.{}", linked.id, f.symbol);
        }
        m.closures.materialized.extend(
            linked
                .exports
                .iter()
                .filter_map(|sym| m.closures.declarations.get(sym).copied()),
        );
    }
    if m.is_commonjs() {
        m.closures
            .materialized
            .extend(m.closures.declarations.values().copied());
    }
    // Unmaterialized declarations need no storage at all.
    m.bindings.retain(|sym, _| {
        m.closures
            .declarations
            .get(sym)
            .is_none_or(|f| m.closures.materialized.contains(f))
    });
    let mut globals: Vec<_> = m
        .bindings
        .iter()
        .filter_map(|(sym, b)| {
            if let Binding::Global { name, .. } = b {
                Some((sym.index(), name.clone()))
            } else {
                None
            }
        })
        .collect();
    globals.sort_by_key(|(sym, _)| *sym);
    m.globals = globals.into_iter().map(|(_, name)| name).collect();
    Ok(m)
}

impl Collector<'_, '_> {
    fn mark_direct(&mut self, stmts: &[Statement<'_>]) {
        for s in stmts {
            if let Some(f) = modules::hoistable(s) {
                self.direct_decls.insert(f.span.start);
            }
            match s {
                Statement::VariableDeclaration(d) if d.kind == VariableDeclarationKind::Var => {
                    for item in &d.declarations {
                        self.direct_vars.insert(item.span.start);
                    }
                }
                _ => {}
            }
        }
    }

    fn record(&mut self, id: &IdentifierReference<'_>, usage: Use) {
        if let Some(reference) = id.reference_id.get().map(|r| self.scoping.get_reference(r))
            && reference.is_value()
            && let Some(sym) = reference.symbol_id()
        {
            let binding = self
                .class_stack
                .iter()
                .rev()
                .find_map(|scope| (scope.source_name == Some(sym)).then_some(scope.name));
            if let Some(binding) = binding {
                self.closures.classes.names.insert(id.span.start, binding);
            }
            self.uses.push((self.owner, binding.unwrap_or(sym), usage));
        }
    }
}

impl<'a> Visit<'a> for Collector<'a, '_> {
    fn visit_function(&mut self, f: &Function<'a>, flags: ScopeFlags) {
        let f = self.alloc(f);
        let Some(body) = &f.body else {
            if let Some(scope) = f.scope_id.get() {
                self.erased_scopes.insert(scope);
            }
            return;
        };
        if f.r#async || f.generator {
            self.error = unsupported(f.span, "generators and async functions");
            return;
        }
        let declaration = f.r#type == FunctionType::FunctionDeclaration && f.id.is_some();
        if declaration && !self.direct_decls.contains(&f.span.start) {
            self.error = unsupported(f.span, "function declarations inside blocks");
            return;
        }
        let scope = f.scope_id.get().expect("semantic ran");
        let index = self.fns.len();
        let id = f.id.as_ref().and_then(|id| id.symbol_id.get());
        let name = f.id.as_ref().map_or("", |id| id.name.as_str());
        let symbol = if declaration {
            let sym = id.expect("named declaration");
            let symbol = format!("tsjs_{}_{}", sanitize(name), sym.index());
            if let Some(previous) = self.closures.declarations.insert(sym, index) {
                self.fns[previous].symbol = format!("{symbol}_shadowed{index}");
            }
            symbol
        } else {
            self.closures.expressions.insert(f.span.start, index);
            format!("tsjs_closure.{index}")
        };
        let self_name = id.filter(|_| !declaration);
        if let Some(sym) = self_name {
            self.closures.self_names.insert(sym, index);
        }
        self.fns.push(FnInfo {
            node: FunctionNode::Ordinary(f),
            scope,
            symbol,
            name,
            parent: self.owner,
            declaration,
            self_name,
            captures: vec![],
            uses_this: false,
            method_source: self.method_sources.get(&f.span.start).copied(),
            class: self
                .class_methods
                .get(&f.span.start)
                .copied()
                .unwrap_or_default(),
        });
        self.mark_direct(&body.statements);
        let outer = std::mem::replace(&mut self.owner, index);
        walk::walk_function(self, f, flags);
        self.owner = outer;
    }

    fn visit_arrow_function_expression(&mut self, f: &ArrowFunctionExpression<'a>) {
        let f = self.alloc(f);
        if f.r#async {
            self.error = unsupported(f.span, "async arrow functions");
            return;
        }
        let index = self.fns.len();
        self.closures.expressions.insert(f.span.start, index);
        self.fns.push(FnInfo {
            node: FunctionNode::Arrow(f),
            scope: f.scope_id.get().expect("semantic ran"),
            symbol: format!("tsjs_closure.{index}"),
            name: "",
            parent: self.owner,
            declaration: false,
            self_name: None,
            captures: vec![],
            uses_this: false,
            method_source: None,
            class: ClassContext::default(),
        });
        if let ArrowFunctionBody::FunctionBody(body) = &f.body {
            self.mark_direct(&body.statements);
        }
        let outer = std::mem::replace(&mut self.owner, index);
        walk::walk_arrow_function_expression(self, f);
        self.owner = outer;
    }

    fn visit_object_property(&mut self, property: &ObjectProperty<'a>) {
        if (property.method || property.kind != PropertyKind::Init)
            && let Expression::FunctionExpression(f) = &property.value
        {
            self.method_sources.insert(f.span.start, property.span);
        }
        walk::walk_object_property(self, property);
    }

    fn visit_class(&mut self, class: &Class<'a>) {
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
                    self.visit_property_key(&m.key);
                    self.method_sources.insert(m.value.span.start, m.span);
                    if m.kind == MethodDefinitionKind::Constructor {
                        self.class_methods.insert(
                            m.value.span.start,
                            ClassContext {
                                constructor: true,
                                derived: class.heritage.is_some(),
                                ..Default::default()
                            },
                        );
                    }
                    self.visit_function(&m.value, m.kind.scope_flags());
                }
                ClassElement::PropertyDefinition(p) if !p.declare && !p.r#type.is_abstract() => {
                    self.visit_property_key(&p.key);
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
                    let parent = self.push_initializer(
                        FunctionNode::StaticBlock(block),
                        block.scope_id.get().unwrap(),
                    );
                    self.mark_direct(&block.body);
                    self.visit_statements(&block.body);
                    self.owner = parent;
                }
                _ => {}
            }
        }
        self.class_stack.pop();
    }

    fn visit_private_identifier(&mut self, id: &PrivateIdentifier<'a>) {
        if let Some(scope) = self
            .class_stack
            .iter()
            .rev()
            .find(|scope| scope.private_names.contains(id.name.as_str()))
        {
            self.closures
                .classes
                .private
                .insert(id.span.start, scope.brand);
            self.uses.push((self.owner, scope.brand, Use::Value));
        }
    }

    fn visit_this_expression(&mut self, _: &ThisExpression) {
        self.mark_lexical_context(|f| f.uses_this = true);
    }

    fn visit_super(&mut self, _: &Super) {
        self.mark_lexical_context(|f| {
            f.uses_this = true;
            f.class.home = true;
        });
    }

    fn visit_new_target(&mut self, _: &NewTarget) {
        self.mark_lexical_context(|f| f.class.new_target = true);
    }

    fn visit_variable_declaration(&mut self, d: &VariableDeclaration<'a>) {
        if d.declare {
            self.error = unsupported(d.span, "ambient (`declare`) variables");
            return;
        }
        if d.kind == VariableDeclarationKind::Var {
            for item in &d.declarations {
                if let BindingPattern::BindingIdentifier(id) = &item.id
                    && let Some(sym) = id.symbol_id.get()
                    && item.init.is_some()
                {
                    self.var_inits
                        .entry(sym)
                        .and_modify(|init| init.1 = false)
                        .or_insert((item.span.end, self.direct_vars.contains(&item.span.start)));
                }
            }
        }
        walk::walk_variable_declaration(self, d);
    }

    fn visit_for_in_statement(&mut self, node: &ForInStatement<'a>) {
        walk::walk_for_in_statement(self, node);
        if let ForStatementLeft::VariableDeclaration(declaration) = &node.left
            && declaration.kind != VariableDeclarationKind::Var
            && let BindingPattern::BindingIdentifier(id) = &declaration.declarations[0].id
            && let Some(sym) = id.symbol_id.get()
        {
            self.closures.decl_ends.insert(sym, node.right.span().end);
        }
    }

    fn visit_variable_declarator(&mut self, d: &VariableDeclarator<'a>) {
        if let BindingPattern::BindingIdentifier(id) = &d.id
            && let Some(sym) = id.symbol_id.get()
        {
            self.closures.decl_ends.insert(sym, d.span.end);
        }
        walk::walk_variable_declarator(self, d);
    }

    fn visit_identifier_reference(&mut self, id: &IdentifierReference<'a>) {
        self.record(id, Use::Value);
    }

    fn visit_call_expression(&mut self, c: &CallExpression<'a>) {
        if matches!(unwrap(&c.callee), Expression::Super(_)) {
            self.mark_lexical_context(|f| {
                f.class.super_call = true;
                f.class.new_target = true;
                f.uses_this = true;
            });
            self.visit_arguments(&c.arguments);
        } else if let Expression::Identifier(id) = unwrap(&c.callee) {
            self.record(id, Use::Call);
            self.visit_arguments(&c.arguments);
        } else {
            walk::walk_call_expression(self, c);
        }
    }

    fn visit_unary_expression(&mut self, u: &UnaryExpression<'a>) {
        if u.operator == UnaryOperator::Typeof
            && let Expression::Identifier(id) = unwrap(&u.argument)
        {
            self.record(id, Use::Typeof);
        } else {
            walk::walk_unary_expression(self, u);
        }
    }
}

struct ClassScope<'a> {
    source_name: Option<SymbolId>,
    name: SymbolId,
    brand: SymbolId,
    private_names: HashSet<&'a str>,
}

impl<'a> Collector<'a, '_> {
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
            self_name: None,
            captures: vec![],
            uses_this: false,
            method_source: None,
            class: ClassContext::default(),
        });
        std::mem::replace(&mut self.owner, index)
    }

    fn mark_lexical_context(&mut self, mark: impl Fn(&mut FnInfo<'a>)) {
        let mut owner = self.owner;
        loop {
            mark(&mut self.fns[owner]);
            if !self.fns[owner].lexical_function() {
                break;
            }
            owner = self.fns[owner].parent;
        }
    }
}
