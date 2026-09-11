//! Generators: `function*` with top-level `yield`.
//!
//! Lowered to an explicit state machine (no LLVM coro intrinsics —
//! those need pass-pipeline support we don't run yet):
//! - `g = genfn(args)` allocates a heap state struct
//!   `{ resume: i64, done: i64, value: f64, params…, locals… }` and
//!   returns it as a `Generator` object — the body does NOT run.
//! - `G$resume(state)` holds the body with a dispatch `switch` on
//!   `resume`; each top-level `yield v` stores `value`, advances
//!   `resume`, and returns `1.0`. Falling off the end stores `done`
//!   and returns `0.0`.
//! - `g.next()` calls resume (unless done) and returns a fresh
//!   `{ value, done }` object. `for-of` consumes it directly.
//!
//! Soundness rules (stated, enforced):
//! - `yield` only as a direct body-level `yield expr;` statement.
//!   Yields inside loops/branches need full coroutine control flow
//!   (planned via `llvm.coro` intrinsics); they are clear errors now.
//! - Generator locals must be numbers/`number[]` (state slots are
//!   8 bytes; objects need shapes — planned).
//! - No shadowing in generator bodies (state fields are positional).

use std::collections::{HashMap, HashSet};

use anyhow::{anyhow, Result};
use inkwell::types::StructType;
use inkwell::values::{BasicValueEnum, FunctionValue, IntValue, PointerValue};
use inkwell::{AddressSpace, IntPredicate};
use oxc_ast::ast::{Expression, Function, Statement};

use super::heap;
use super::shape;
use super::{expect_num, Gen, Val, ValKind};

pub(crate) const GENERATOR: &str = "Generator";

/// Generator value-shape registry helpers live on `Gen`
/// (`generators`, `generator_layouts`, `gen_shapes`).

/// State-struct field kinds for one generator body (owned: no AST
/// lifetimes needed at call sites).
fn layout<'a>(
    gen: &Gen<'_>,
    f: &Function<'a>,
    params: &HashSet<String>,
    param_order: Vec<String>,
) -> Result<super::GeneratorLayout> {
    let body = f
        .body
        .as_ref()
        .ok_or_else(|| anyhow!("generator needs a body"))?;
    let mut fields: Vec<(String, ValKind)> = Vec::new();
    let mut index: HashMap<String, u32> = HashMap::new();
    let mut seen: HashSet<String> = HashSet::new();

    let mut push = |name: String, kind: ValKind| -> Result<()> {
        if seen.contains(&name) {
            anyhow::bail!("shadowing unsupported in generator bodies (`{name}`)");
        }
        seen.insert(name.clone());
        index.insert(name.clone(), fields.len() as u32);
        fields.push((name, kind));
        Ok(())
    };

    for p in params.iter() {
        push(p.clone(), ValKind::Num)?;
    }
    for stmt in body.statements.iter() {
        collect_locals(gen, stmt, params, &mut push)?;
        check_yield_placement(stmt)?;
    }
    Ok(super::GeneratorLayout {
        fields,
        index,
        params: param_order,
    })
}

/// Collect `let/const` names anywhere in the body (flattened; shadowing
/// rejected). Kinds from annotations/inits (numbers and arrays only).
fn collect_locals(
    gen: &Gen<'_>,
    stmt: &Statement<'_>,
    params: &HashSet<String>,
    push: &mut dyn FnMut(String, ValKind) -> Result<()>,
) -> Result<()> {
    match stmt {
        Statement::VariableDeclaration(decl) => {
            for d in decl.declarations.iter() {
                let name = super::binding_name(&d.id);
                if name == "<destructuring-unsupported>" {
                    anyhow::bail!("destructuring unsupported in generators");
                }
                let annotated = d
                    .type_annotation
                    .as_ref()
                    .map_or(crate::types::LangType::Unknown, |a| {
                        crate::types::from_ts_annotation(&a.type_annotation)
                    });
                let kind = match (&d.init, annotated) {
                    (_, crate::types::LangType::NumberArray) => ValKind::Arr,
                    (Some(e), _) => match shape::infer_kind(gen, e, params)? {
                        ValKind::Obj => {
                            anyhow::bail!("object locals unsupported in generators (`{name}`)")
                        }
                        k => k,
                    },
                    (None, _) => ValKind::Num,
                };
                push(name, kind)?;
            }
        }
        Statement::BlockStatement(b) => {
            for s in b.body.iter() {
                collect_locals(gen, s, params, push)?;
            }
        }
        Statement::IfStatement(is) => {
            collect_locals(gen, &is.consequent, params, push)?;
            if let Some(a) = &is.alternate {
                collect_locals(gen, a, params, push)?;
            }
        }
        Statement::WhileStatement(w) => collect_locals(gen, &w.body, params, push)?,
        Statement::ForStatement(f) => {
            if let Some(init) = &f.init {
                if let super::ForStatementInit::VariableDeclaration(d) = init {
                    for dd in d.declarations.iter() {
                        let name = super::binding_name(&dd.id);
                        push(name, ValKind::Num)?;
                    }
                }
            }
            collect_locals(gen, &f.body, params, push)?;
        }
        Statement::ForOfStatement(fo) => {
            if let super::ForStatementLeft::VariableDeclaration(d) = &fo.left {
                for dd in d.declarations.iter() {
                    let name = super::binding_name(&dd.id);
                    push(name, ValKind::Num)?;
                }
            }
            collect_locals(gen, &fo.body, params, push)?;
        }
        _ => {}
    }
    Ok(())
}

/// Yields are legal only as direct body-level `yield expr;`.
fn check_yield_placement(stmt: &Statement<'_>) -> Result<()> {
    match stmt {
        Statement::ExpressionStatement(es) => match &es.expression {
            Expression::YieldExpression(y) => {
                if y.delegate {
                    anyhow::bail!("yield* delegation planned (not in V0)");
                }
                Ok(())
            }
            _ => check_no_nested_yield(&es.expression),
        },
        Statement::BlockStatement(b) => {
            for s in b.body.iter() {
                // A bare block at top level still sequences statements —
                // allow yields directly inside it.
                if let Statement::ExpressionStatement(es) = s {
                    if matches!(&es.expression, Expression::YieldExpression(_)) {
                        check_yield_placement(s)?;
                        continue;
                    }
                }
                check_no_nested_yield_stmt(s)?;
            }
            Ok(())
        }
        _ => check_no_nested_yield_stmt(stmt),
    }
}

fn check_no_nested_yield_stmt(stmt: &Statement<'_>) -> Result<()> {
    match stmt {
        Statement::ExpressionStatement(es) => check_no_nested_yield(&es.expression),
        Statement::VariableDeclaration(d) => {
            for v in d.declarations.iter() {
                if let Some(e) = &v.init {
                    check_no_nested_yield(e)?;
                }
            }
            Ok(())
        }
        Statement::ReturnStatement(r) => {
            if let Some(e) = &r.argument {
                check_no_nested_yield(e)?;
            }
            Ok(())
        }
        Statement::IfStatement(is) => {
            check_no_nested_yield(&is.test)?;
            check_no_nested_yield_stmt(&is.consequent)?;
            if let Some(a) = &is.alternate {
                check_no_nested_yield_stmt(a)?;
            }
            Ok(())
        }
        Statement::BlockStatement(b) => {
            for s in b.body.iter() {
                check_no_nested_yield_stmt(s)?;
            }
            Ok(())
        }
        Statement::WhileStatement(w) => {
            check_no_nested_yield(&w.test)?;
            check_no_nested_yield_stmt(&w.body)
        }
        Statement::ForStatement(f) => {
            if let Some(t) = &f.test {
                check_no_nested_yield(t)?;
            }
            if let Some(u) = &f.update {
                check_no_nested_yield(u)?;
            }
            check_no_nested_yield_stmt(&f.body)
        }
        Statement::ForOfStatement(f) => {
            check_no_nested_yield(&f.right)?;
            check_no_nested_yield_stmt(&f.body)
        }
        _ => Ok(()),
    }
}

fn check_no_nested_yield(e: &Expression<'_>) -> Result<()> {
    match e {
        Expression::YieldExpression(_) => {
            anyhow::bail!("yield inside expressions/control flow planned — keep yields as top-level `yield v;` statements")
        }
        Expression::BinaryExpression(be) => {
            check_no_nested_yield(&be.left)?;
            check_no_nested_yield(&be.right)
        }
        Expression::LogicalExpression(le) => {
            check_no_nested_yield(&le.left)?;
            check_no_nested_yield(&le.right)
        }
        Expression::UnaryExpression(ue) => check_no_nested_yield(&ue.argument),
        Expression::CallExpression(ce) => {
            check_no_nested_yield(&ce.callee)?;
            for a in ce.arguments.iter() {
                if let Some(ae) = a.as_expression() {
                    check_no_nested_yield(ae)?;
                }
            }
            Ok(())
        }
        Expression::ArrayExpression(arr) => {
            for el in arr.elements.iter() {
                if let Some(ae) = el.as_expression() {
                    check_no_nested_yield(ae)?;
                }
            }
            Ok(())
        }
        Expression::ConditionalExpression(ce) => {
            check_no_nested_yield(&ce.test)?;
            check_no_nested_yield(&ce.consequent)?;
            check_no_nested_yield(&ce.alternate)
        }
        Expression::AssignmentExpression(ae) => check_no_nested_yield(&ae.right),
        Expression::AwaitExpression(ae) => check_no_nested_yield(&ae.argument),
        Expression::ImportExpression(ie) => {
            check_no_nested_yield(&ie.source)?;
            if let Some(o) = &ie.options {
                check_no_nested_yield(o)?;
            }
            Ok(())
        }
        Expression::ParenthesizedExpression(p) => check_no_nested_yield(&p.expression),
        _ => Ok(()),
    }
}

/// State struct: `{ resume: i64, done: i64, value: f64, slots… }`.
fn state_ty<'ctx>(
    gen: &Gen<'ctx>,
    layout: &super::GeneratorLayout,
) -> inkwell::types::StructType<'ctx> {
    let i64t: inkwell::types::BasicTypeEnum<'ctx> = gen.context.i64_type().into();
    let f64t: inkwell::types::BasicTypeEnum<'ctx> = gen.context.f64_type().into();
    let ptr: inkwell::types::BasicTypeEnum<'ctx> = gen
        .context
        .ptr_type(AddressSpace::default())
        .into();
    let mut slots: Vec<inkwell::types::BasicTypeEnum<'ctx>> = vec![i64t, i64t, f64t];
    for (_, k) in layout.fields.iter() {
        slots.push(match k {
            ValKind::Num => f64t,
            ValKind::Arr | ValKind::Obj | ValKind::Str | ValKind::Func => ptr,
        });
    }
    gen.context.struct_type(&slots, false)
}

/// Field GEP always positioned in the resume ENTRY block (dominates
/// every dispatch target — required for SSA validity across jumps).
/// Pure `inbounds` GEPs hoist safely.
fn field<'ctx>(
    gen: &Gen<'ctx>,
    ty: inkwell::types::StructType<'ctx>,
    base: PointerValue<'ctx>,
    idx: u32,
    what: &str,
) -> Result<PointerValue<'ctx>> {
    gen.builder
        .build_struct_gep(ty, base, idx, what)
        .map_err(|e| anyhow!("{what} gep: {e:?}"))
}

/// Entry-positioned field GEP (see [`field`]). Falls back to inline
/// emission when the entry has no terminator yet (normal functions —
/// same-block uses dominate trivially there).
pub(crate) fn state_field_ptr<'ctx>(
    gen: &Gen<'ctx>,
    sty: inkwell::types::StructType<'ctx>,
    state: PointerValue<'ctx>,
    idx: u32,
    what: &str,
) -> Result<PointerValue<'ctx>> {
    let cur = gen
        .builder
        .get_insert_block()
        .ok_or_else(|| anyhow!("no insert block"))?;
    let func = cur.get_parent().expect("in function");
    let entry = func.get_first_basic_block().expect("entry");
    match entry.get_terminator() {
        Some(term) => {
            gen.builder.position_before(&term);
            let fp = gen
                .builder
                .build_struct_gep(sty, state, idx, what)
                .map_err(|e| anyhow!("{what} gep: {e:?}"))?;
            gen.builder.position_at_end(cur);
            Ok(fp)
        }
        None => gen
            .builder
            .build_struct_gep(sty, state, idx, what)
            .map_err(|e| anyhow!("{what} gep: {e:?}")),
    }
}

/// Declare the resume function `G$resume(state: ptr) -> f64` and record
/// the owned layout for call sites.
pub(crate) fn declare(gen: &mut Gen<'_>, gname: &str, f: &Function<'_>) -> Result<()> {
    if f.r#async {
        anyhow::bail!("async generators need async support (planned after imports)");
    }
    if gen.functions.contains_key(gname) {
        anyhow::bail!("`{gname}` defined as both function and generator");
    }
    gen.claim(gname)?;
    let fname = format!("{gname}$resume");
    if gen.module.get_function(&fname).is_none() {
        let ptr = gen.context.ptr_type(AddressSpace::default());
        let f64t = gen.context.f64_type();
        let fv = gen
            .module
            .add_function(&fname, f64t.fn_type(&[ptr.into()], false), None);
        gen.mark_nounwind(fv);
    }
    let mut param_order = Vec::new();
    let mut params = HashSet::new();
    for p in f.params.items.iter() {
        let pname = super::binding_name(&p.pattern);
        params.insert(pname.clone());
        param_order.push(pname);
    }
    let lay = layout(gen, f, &params, param_order)?;
    gen.generator_layouts.insert(gname.to_string(), lay);
    gen.generators.insert(gname.to_string());
    Ok(())
}

/// Define the resume function with dispatch + register the value shape.
pub(crate) fn define(gen: &mut Gen<'_>, gname: &str, f: &Function<'_>) -> Result<()> {
    let fname = format!("{gname}$resume");
    let fv = gen
        .module
        .get_function(&fname)
        .ok_or_else(|| anyhow!("`{fname}` was not declared"))?;

    let mut params = HashSet::new();
    let mut param_order = Vec::new();
    for p in f.params.items.iter() {
        let pname = super::binding_name(&p.pattern);
        params.insert(pname.clone());
        param_order.push(pname);
    }
    let lay = layout(gen, f, &params, param_order)?;
    let sty = state_ty(gen, &lay);

    // Generator value shape (for printing/method dispatch).
    let shape_id = gen.shapes.len() as u32;
    gen.shapes.push(super::shape::Shape {
        fields: Vec::new(),
        class: Some(format!("{GENERATOR}${gname}")),
    });
    gen.gen_shapes.insert(gname.to_string(), shape_id);
    // `{ value, done }` shape for `next()` results.
    let next_shape = gen.shapes.len() as u32;
    gen.shapes.push(super::shape::Shape {
        fields: vec![
            super::shape::Field {
                name: "value".to_string(),
                kind: ValKind::Num,
                shape: None,
            },
            super::shape::Field {
                name: "done".to_string(),
                kind: ValKind::Num,
                shape: None,
            },
        ],
        class: None,
    });
    gen.gen_shapes.insert(format!("{gname}$next"), next_shape);

    let entry = gen.context.append_basic_block(fv, "entry");
    let caller_block = gen.builder.get_insert_block();
    gen.builder.position_at_end(entry);

    let saved_vars = std::mem::take(&mut gen.vars);
    let saved_scopes = std::mem::take(&mut gen.scopes);
    let saved_state = gen.state_mode.take();
    gen.push_scope();

    let state = fv
        .get_nth_param(0)
        .ok_or_else(|| anyhow!("resume missing state"))?;
    let state = match state {
        BasicValueEnum::PointerValue(p) => p,
        other => anyhow::bail!("generator state is not ptr: {other:?}"),
    };
    gen.state_mode = Some(super::StateMode {
        struct_ty: sty,
        state,
        layout: lay.clone(),
    });

    // Generator state is heap: every local outlives its resume segment,
    // so nothing inside may stack-promote (would dangle after return).
    let saved_escaped = std::mem::take(&mut gen.escaped);
    for (n, _) in lay.fields.iter() {
        gen.escaped.insert(n.clone());
    }

    // Params live in state fields — bind them as variables up front so
    // body code reads them through the normal slot path.
    for pname in lay.params.iter() {
        let idx = lay.index[pname];
        let fp = field(gen, sty, state, 3 + idx, "gen.param.bind")?;
        gen.declare_var(pname.clone(), super::Gen::num_slot(fp));
    }

    // Params live in state fields (stored by the *call*, not here —
    // the call site writes them; resume only reads).
    let body = f.body.as_ref().expect("checked");
    let n = body.statements.len();

    // One block per statement boundary + terminal done block.
    let mut blocks = Vec::with_capacity(n + 1);
    for _k in 0..=n {
        blocks.push(gen.context.append_basic_block(fv, "gen.step"));
    }
    // Dispatch on resume index.
    let i64t = gen.context.i64_type();
    let resume_p = field(gen, sty, state, 0, "gen.resume.p")?;
    let resume = gen
        .builder
        .build_load(i64t, resume_p, "gen.resume")
        .map_err(|e| anyhow!("resume load: {e:?}"))?;
    let resume = match resume {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("resume is not i64: {other:?}"),
    };
    let done_bb = gen.context.append_basic_block(fv, "gen.done.dispatch");
    let cases: Vec<(inkwell::values::IntValue<'_>, inkwell::basic_block::BasicBlock<'_>)> =
        blocks
            .iter()
            .enumerate()
            .map(|(k, bb)| (i64t.const_int(k as u64, false), *bb))
            .collect();
    gen.builder
        .build_switch(resume, done_bb, &cases)
        .map_err(|e| anyhow!("dispatch: {e:?}"))?;
    gen.builder.position_at_end(done_bb);
    finish_done(gen, sty, state)?;
    let _ = n;

    // Lower each statement at its boundary block.
    for (k, stmt) in body.statements.iter().enumerate() {
        gen.builder.position_at_end(blocks[k]);
        match stmt {
            Statement::ExpressionStatement(es) => match &es.expression {
                Expression::YieldExpression(y) => {
                    let v = match &y.argument {
                        Some(e) => expect_num(gen.compile_expression(e)?, "yield")?,
                        None => gen.context.f64_type().const_float(0.0),
                    };
                    let value_p = field(gen, sty, state, 2, "gen.value.p")?;
                    gen.builder
                        .build_store(value_p, v)
                        .map_err(|e| anyhow!("yield store: {e:?}"))?;
                    gen.builder
                        .build_store(resume_p, i64t.const_int(k as u64 + 1, false))
                        .map_err(|e| anyhow!("resume store: {e:?}"))?;
                    let one = gen.context.f64_type().const_float(1.0);
                    gen.builder
                        .build_return(Some(&one))
                        .map_err(|e| anyhow!("yield return: {e:?}"))?;
                }
                _ => {
                    gen.compile_expression(&es.expression)?;
                    if gen.needs_terminator() {
                        gen.builder
                            .build_unconditional_branch(blocks[k + 1])
                            .map_err(|e| anyhow!("gen step: {e:?}"))?;
                    }
                }
            },
            _ => {
                gen.compile_statement(stmt)?;
                if gen.needs_terminator() {
                    gen.builder
                        .build_unconditional_branch(blocks[k + 1])
                        .map_err(|e| anyhow!("gen step: {e:?}"))?;
                }
            }
        }
    }
    // Falling off the end: done.
    gen.builder.position_at_end(blocks[n]);
    finish_done(gen, sty, state)?;

    gen.pop_scope();
    gen.vars = saved_vars;
    gen.scopes = saved_scopes;
    gen.state_mode = saved_state;
    gen.escaped = saved_escaped;
    if let Some(bb) = caller_block {
        gen.builder.position_at_end(bb);
    }
    Ok(())
}

/// Mark done + return 0.0 (blocks[n] and the dispatch default).
fn finish_done<'ctx>(
    gen: &mut Gen<'ctx>,
    sty: inkwell::types::StructType<'ctx>,
    state: PointerValue<'ctx>,
) -> Result<()> {
    if !gen.needs_terminator() {
        return Ok(());
    }
    let i64t = gen.context.i64_type();
    let done_p = field(gen, sty, state, 1, "gen.done.p")?;
    gen.builder
        .build_store(done_p, i64t.const_int(1, false))
        .map_err(|e| anyhow!("done store: {e:?}"))?;
    let zero = gen.context.f64_type().const_float(0.0);
    gen.builder
        .build_return(Some(&zero))
        .map_err(|e| anyhow!("gen return: {e:?}"))?;
    Ok(())
}

/// Lower `genfn(args)` — allocates state, stores params, returns the
/// generator object (body does NOT run yet — spec lazy start).
pub(crate) fn lower_call<'ctx>(
    gen: &mut Gen<'ctx>,
    gname: &str,
    args: &[oxc_ast::ast::Argument<'_>],
) -> Result<Val<'ctx>> {
    let lay = gen
        .generator_layouts
        .get(gname)
        .ok_or_else(|| anyhow!("generator `{gname}` was not declared"))?
        .clone();
    let sty = state_ty(gen, &lay);
    let size = sty.size_of().expect("state struct is sized");
    let state = heap::ts_alloc(gen, size, "gen.state")?;

    // resume = 0, done = 0.
    let i64t = gen.context.i64_type();
    for (idx, v) in [0, 0].iter().enumerate() {
        let p = field(gen, sty, state, idx as u32, "gen.init")?;
        gen.builder
            .build_store(p, i64t.const_int(*v, false))
            .map_err(|e| anyhow!("state init: {e:?}"))?;
    }
    // Params into state fields.
    if args.len() != lay.params.len() {
        anyhow::bail!(
            "arity mismatch calling generator `{gname}`: expected {}, got {}",
            lay.params.len(),
            args.len()
        );
    }
    for (i, pname) in lay.params.iter().enumerate() {
        let e = super::argument_to_expression(&args[i])?;
        let v = expect_num(gen.compile_expression(e)?, "generator arg")?;
        let idx = lay.index[pname];
        let fp = field(gen, sty, state, 3 + idx, "gen.param")?;
        gen.builder
            .build_store(fp, v)
            .map_err(|e| anyhow!("param store: {e:?}"))?;
    }

    let shape = *gen
        .gen_shapes
        .get(gname)
        .ok_or_else(|| anyhow!("generator `{gname}` was not defined"))?;
    Ok(Val::Obj { ptr: state, shape })
}

/// Lower `g.next()` — resume unless done; returns `{ value, done }`.
pub(crate) fn lower_next<'ctx>(
    gen: &mut Gen<'ctx>,
    gname: &str,
    state: PointerValue<'ctx>,
) -> Result<Val<'ctx>> {
    let resume_name = format!("{gname}$resume");
    lower_next_by_name(gen, gname, &resume_name, state)
}

fn lower_next_by_name<'ctx>(
    gen: &mut Gen<'ctx>,
    gname: &str,
    resume_name: &str,
    state: PointerValue<'ctx>,
) -> Result<Val<'ctx>> {
    let i64t = gen.context.i64_type();
    let f64t = gen.context.f64_type();
    // Re-derive the state struct type from the generator layout is
    // complex here; instead read fields by fixed header offsets:
    // resume @0, done @1, value @2 (all layouts share the header).
    let header: inkwell::types::StructType<'ctx> = gen.context.struct_type(
        &[
            i64t.into(),
            i64t.into(),
            f64t.into(),
        ],
        false,
    );
    let done_p = field(gen, header, state, 1, "gen.done.p")?;
    let done = gen
        .builder
        .build_load(i64t, done_p, "gen.done")
        .map_err(|e| anyhow!("done load: {e:?}"))?;
    let done = match done {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("done is not i64: {other:?}"),
    };
    let is_done = gen
        .builder
        .build_int_compare(IntPredicate::NE, done, i64t.const_zero(), "gen.finished")
        .map_err(|e| anyhow!("done cmp: {e:?}"))?;
    let parent = gen.current_fn()?;
    let skip = gen.context.append_basic_block(parent, "next.skip");
    let run = gen.context.append_basic_block(parent, "next.run");
    let merge = gen.context.append_basic_block(parent, "next.merge");
    gen.builder
        .build_conditional_branch(is_done, skip, run)
        .map_err(|e| anyhow!("next br: {e:?}"))?;
    gen.builder.position_at_end(skip);
    gen.builder
        .build_unconditional_branch(merge)
        .map_err(|e| anyhow!("next merge: {e:?}"))?;
    gen.builder.position_at_end(run);
    let resume = gen
        .module
        .get_function(resume_name)
        .ok_or_else(|| anyhow!("`{resume_name}` was not declared"))?;
    gen.builder
        .build_call(resume, &[state.into()], "resume")
        .map_err(|e| anyhow!("resume call: {e:?}"))?;
    gen.builder
        .build_unconditional_branch(merge)
        .map_err(|e| anyhow!("next merge: {e:?}"))?;
    gen.builder.position_at_end(merge);

    let value_p = field(gen, header, state, 2, "gen.value.p")?;
    let value = gen
        .builder
        .build_load(f64t, value_p, "gen.value")
        .map_err(|e| anyhow!("value load: {e:?}"))?;
    let value = match value {
        BasicValueEnum::FloatValue(v) => v,
        other => anyhow::bail!("yielded value is not f64: {other:?}"),
    };
    let done2_p = field(gen, header, state, 1, "gen.done.p")?;
    let done2 = gen
        .builder
        .build_load(i64t, done2_p, "gen.done2")
        .map_err(|e| anyhow!("done load: {e:?}"))?;
    let done2 = match done2 {
        BasicValueEnum::IntValue(v) => v,
        other => anyhow::bail!("done is not i64: {other:?}"),
    };
    let done_f = gen
        .builder
        .build_unsigned_int_to_float(done2, f64t, "gen.done.f")
        .map_err(|e| anyhow!("done cvt: {e:?}"))?;

    // Fresh `{ value, done }` (registered next-shape).
    let next_shape = *gen
        .gen_shapes
        .get(&format!("{gname}$next"))
        .ok_or_else(|| anyhow!("generator `{gname}` was not defined"))?;
    let shape = gen.shapes[next_shape as usize].clone();
    let struct_ty = shape.llvm_ty(gen);
    let base = heap::ts_alloc(gen, struct_ty.size_of().expect("sized"), "next")?;
    let vp = super::shape::field_ptr(gen, struct_ty, base, 0, "next.value")?;
    gen.builder
        .build_store(vp, value)
        .map_err(|e| anyhow!("next store: {e:?}"))?;
    let dp = super::shape::field_ptr(gen, struct_ty, base, 1, "next.done")?;
    gen.builder
        .build_store(dp, done_f)
        .map_err(|e| anyhow!("next store: {e:?}"))?;
    Ok(Val::Obj {
        ptr: base,
        shape: next_shape,
    })
}
