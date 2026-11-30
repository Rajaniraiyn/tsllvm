//! Split the lexical declaration from the legacy var binding in Annex B.3.2.

use std::collections::{HashMap, HashSet};

use oxc_allocator::{Allocator, Box as ArenaBox, Dummy, ReplaceWith};
use oxc_ast::ast::*;
use oxc_ast_visit::{Visit, VisitMut, walk, walk_mut};
use oxc_semantic::Scoping;
use oxc_span::{GetSpan, Span};
use oxc_syntax::reference::Reference;
use oxc_syntax::scope::{ScopeFlags, ScopeId};
use oxc_syntax::symbol::{SymbolFlags, SymbolId};

pub(crate) fn normalize_if_functions<'a>(program: &mut Program<'a>, arena: &'a Allocator) {
    if program.source_type.is_module()
        || program.source_type.is_typescript()
        || program.directives.iter().any(Directive::is_use_strict)
    {
        return;
    }
    IfFunctions { arena }.visit_program(program);
}

struct IfFunctions<'a> {
    arena: &'a Allocator,
}

impl<'a> IfFunctions<'a> {
    fn wrap(&self, statement: &mut Statement<'a>) {
        if matches!(statement, Statement::FunctionDeclaration(f) if !f.r#async && !f.generator) {
            // Annex B.3.3 treats a bare declaration as a one-statement Block.
            statement.replace_with(|declaration| {
                let mut block = BlockStatement::dummy(self.arena);
                block.span = declaration.span();
                block.body.push(declaration);
                Statement::BlockStatement(ArenaBox::new_in(block, &self.arena))
            });
        }
    }
}

impl<'a> VisitMut<'a> for IfFunctions<'a> {
    fn visit_if_statement(&mut self, statement: &mut IfStatement<'a>) {
        self.wrap(&mut statement.consequent);
        if let Some(otherwise) = &mut statement.alternate {
            self.wrap(otherwise);
        }
        walk_mut::walk_if_statement(self, statement);
    }

    fn visit_function(&mut self, function: &mut Function<'a>, flags: ScopeFlags) {
        if !function
            .body
            .as_ref()
            .is_some_and(|body| body.directives.iter().any(Directive::is_use_strict))
        {
            walk_mut::walk_function(self, function, flags);
        }
    }

    fn visit_arrow_function_expression(&mut self, function: &mut ArrowFunctionExpression<'a>) {
        if !matches!(&function.body, ArrowFunctionBody::FunctionBody(body)
            if body.directives.iter().any(Directive::is_use_strict))
        {
            walk_mut::walk_arrow_function_expression(self, function);
        }
    }

    fn visit_class(&mut self, _: &mut Class<'a>) {
        // The entire class definition is strict code.
    }
}

pub(super) struct AnnexB {
    pub(super) scoping: Scoping,
    pub(super) declarations: HashMap<u32, (SymbolId, Option<SymbolId>)>,
}

struct BlockFunction<'a> {
    scope: ScopeId,
    function: &'a Function<'a>,
}

struct Collector<'a, 's> {
    scoping: &'s Scoping,
    functions: Vec<BlockFunction<'a>>,
    params: HashMap<ScopeId, &'a FormalParameters<'a>>,
    direct: HashSet<SymbolId>,
}

impl<'a> Collector<'a, '_> {
    fn collect_block(&mut self, scope: ScopeId, stmts: &'a [Statement<'a>]) {
        if self.scoping.scope_flags(scope).is_strict_mode() {
            return;
        }
        for statement in stmts {
            if let Statement::FunctionDeclaration(f) = statement
                && !f.r#async
                && !f.generator
                && f.body.is_some()
                && f.id.is_some()
            {
                self.functions.push(BlockFunction { scope, function: f });
            }
        }
    }

    fn collect_direct(&mut self, stmts: &[Statement<'a>]) {
        self.direct.extend(stmts.iter().filter_map(|statement| {
            if let Statement::FunctionDeclaration(f) = statement {
                f.id.as_ref()?.symbol_id.get()
            } else {
                None
            }
        }));
    }
}

impl<'a> Visit<'a> for Collector<'a, '_> {
    fn visit_block_statement(&mut self, block: &BlockStatement<'a>) {
        let block = self.alloc(block);
        self.collect_block(block.scope_id.get().unwrap(), &block.body);
        walk::walk_block_statement(self, block);
    }

    fn visit_switch_statement(&mut self, statement: &SwitchStatement<'a>) {
        let statement = self.alloc(statement);
        let scope = statement.scope_id.get().unwrap();
        for case in &statement.cases {
            self.collect_block(scope, &case.consequent);
        }
        walk::walk_switch_statement(self, statement);
    }

    fn visit_function(&mut self, f: &Function<'a>, flags: ScopeFlags) {
        let f = self.alloc(f);
        if let Some(body) = &f.body {
            self.params.insert(f.scope_id.get().unwrap(), &f.params);
            self.collect_direct(&body.statements);
        }
        walk::walk_function(self, f, flags);
    }

    fn visit_arrow_function_expression(&mut self, f: &ArrowFunctionExpression<'a>) {
        let f = self.alloc(f);
        self.params.insert(f.scope_id.get().unwrap(), &f.params);
        if let ArrowFunctionBody::FunctionBody(body) = &f.body {
            self.collect_direct(&body.statements);
        }
        walk::walk_arrow_function_expression(self, f);
    }
}

pub(super) fn prepare<'a>(program: &'a Program<'a>, scoping: &Scoping) -> Option<AnnexB> {
    if program.source_type.is_typescript() || program.source_type.is_module() {
        return None;
    }
    let mut collector = Collector {
        scoping,
        functions: Vec::new(),
        params: HashMap::new(),
        direct: HashSet::new(),
    };
    collector.collect_direct(&program.body);
    collector.visit_program(program);
    if collector.functions.is_empty() {
        return None;
    }

    let mut scopes = scoping.clone_in_with_semantic_ids_with_another_arena();
    let mut declarations = HashMap::new();
    let mut names = HashSet::new();
    let mut moved = Vec::new();
    for item in &collector.functions {
        let id = item.function.id.as_ref().unwrap();
        let original = id.symbol_id.get().unwrap();
        let lexical = scopes.get_binding(item.scope, id.name).unwrap_or_else(|| {
            let symbol = scopes.create_symbol(
                id.span,
                id.name,
                SymbolFlags::Function,
                item.scope,
                scoping.symbol_declaration(original),
            );
            scopes.add_binding(item.scope, id.name, symbol);
            symbol
        });
        if scoping.symbol_scope_id(original) != item.scope
            && !collector.direct.contains(&original)
            && !scoping.symbol_flags(original).is_variable()
        {
            moved.push((original, id.name));
        }
        declarations.insert(item.function.span.start, (lexical, None));
        names.insert(id.name.as_str());
    }

    // Oxc may move the lexical symbol into the var scope even when replacing
    // the declaration with a var would cross a lexical conflict. Remove those
    // synthetic var bindings before testing which declarations can copy out.
    for &(original, name) in &moved {
        let scope = scoping.symbol_scope_id(original);
        if scopes.get_binding(scope, name) == Some(original) {
            scopes.remove_binding(scope, name);
        }
    }

    for item in &collector.functions {
        let f = item.function;
        let id = f.id.as_ref().unwrap();
        let mut alias = None;
        for scope in scopes
            .scope_ancestors(item.scope)
            .skip(1)
            .collect::<Vec<_>>()
        {
            let existing = scopes.get_binding(scope, id.name);
            if scopes.scope_flags(scope).is_var() {
                if collector
                    .params
                    .get(&scope)
                    .is_some_and(|params| parameters_bind(params, id.name.as_str()))
                    || existing.is_some_and(|sym| lexical_conflict(&scopes, sym, &collector.direct))
                {
                    break;
                }
                alias = Some(existing.unwrap_or_else(|| {
                    let symbol = scopes.create_symbol(
                        id.span,
                        id.name,
                        SymbolFlags::FunctionScopedVariable,
                        scope,
                        scoping.symbol_declaration(id.symbol_id.get().unwrap()),
                    );
                    scopes.add_binding(scope, id.name, symbol);
                    symbol
                }));
                break;
            }
            if existing.is_some_and(|sym| {
                let flags = scopes.symbol_flags(sym);
                !(flags.is_catch_variable() && flags.is_function_scoped_declaration())
            }) {
                break;
            }
        }
        declarations.get_mut(&f.span.start).unwrap().1 = alias;
    }

    let mut resolver = Resolver {
        scoping: &mut scopes,
        names: &names,
        params: &collector.params,
    };
    resolver.visit_program(program);
    Some(AnnexB {
        scoping: scopes,
        declarations,
    })
}

fn lexical_conflict(scoping: &Scoping, sym: SymbolId, direct: &HashSet<SymbolId>) -> bool {
    let flags = scoping.symbol_flags(sym);
    flags.is_block_scoped()
        || flags.is_const_variable()
        || flags.is_class()
        || (flags.is_function()
            && !flags.is_function_scoped_declaration()
            && !direct.contains(&sym))
}

fn parameters_bind(params: &FormalParameters<'_>, name: &str) -> bool {
    params.items.iter().any(|param| {
        param
            .pattern
            .any_binding_identifiers(&mut |id| id.name.as_str() == name)
    }) || params.rest.as_ref().is_some_and(|rest| {
        rest.rest
            .argument
            .any_binding_identifiers(&mut |id| id.name.as_str() == name)
    })
}

struct Resolver<'a, 's> {
    scoping: &'s mut Scoping,
    names: &'s HashSet<&'a str>,
    params: &'s HashMap<ScopeId, &'a FormalParameters<'a>>,
}

impl<'a> Visit<'a> for Resolver<'a, '_> {
    fn visit_identifier_reference(&mut self, id: &IdentifierReference<'a>) {
        if !self.names.contains(id.name.as_str()) {
            return;
        }
        let Some(reference_id) = id.reference_id.get() else {
            return;
        };
        let reference = self.scoping.get_reference(reference_id);
        if !reference.is_value() {
            return;
        }
        let resolved = resolve(self.scoping, id, reference.scope_id(), self.params);
        let previous = reference.symbol_id();
        if previous != resolved {
            let node = reference.node_id();
            let scope = reference.scope_id();
            let flags = reference.flags();
            if let Some(sym) = previous {
                self.scoping.delete_resolved_reference(sym, reference_id);
            }
            let new = if let Some(sym) = resolved {
                self.scoping.add_resolved_reference(sym, reference_id);
                Reference::new_with_symbol_id(node, sym, scope, flags)
            } else {
                Reference::new(node, scope, flags)
            };
            *self.scoping.get_reference_mut(reference_id) = new;
        }
    }
}

fn resolve(
    scoping: &Scoping,
    id: &IdentifierReference<'_>,
    start: ScopeId,
    params: &HashMap<ScopeId, &FormalParameters<'_>>,
) -> Option<SymbolId> {
    for scope in scoping.scope_ancestors(start) {
        if let Some(sym) = scoping.get_binding(scope, id.name)
            && params.get(&scope).is_none_or(|params| {
                !contains(params.span, id.span()) || parameters_bind(params, id.name.as_str())
            })
        {
            return Some(sym);
        }
        let flags = scoping.scope_flags(scope);
        if id.name == "arguments" && flags.is_function() && !flags.is_arrow() {
            break;
        }
    }
    None
}

fn contains(outer: Span, inner: Span) -> bool {
    outer.start <= inner.start && outer.end >= inner.end
}
