//! Classes: sealed-shape instances + static method dispatch.
//!
//! `class C { x = 0; constructor(a) { this.x = a; } m() { return this.x; } }`
//! lowers to: a heap struct (field layout from property definitions +
//! constructor `this.*` assignments, fixed offsets), a `C_ctor` function,
//! and one `C_<method>` function per method. `new C(v)` allocates,
//! zero-fills (deterministic fields — no uninitialized reads), and runs
//! the ctor. `c.m(v)` compiles to a direct call when `c`'s class is known
//! at compile time (the typed fast path); unknown receivers are errors,
//! not silent dynamic dispatch.
//!
//! V0 limits: no `extends`, no `static` members, no getters/setters,
//! no private `#` fields, methods take/return numbers.

use std::collections::{HashMap, HashSet};

use anyhow::{anyhow, Result};
use inkwell::types::BasicMetadataTypeEnum;
use inkwell::values::{BasicValueEnum, PointerValue};
use inkwell::AddressSpace;
use oxc_ast::ast::{
    AssignmentTarget, Class, ClassElement, Expression, MethodDefinitionKind, Statement,
};

use super::heap;
use super::shape::{self, Shape};
use super::{binding_name, expect_num, Gen, Val, ValKind};
use crate::codegen::argument_to_expression;

/// Lowered class: shape + entry-point names (mangled `Class$method`).
/// Names (not values) are stored so no lifetime transmutes are needed;
/// lookup happens against the module at each use site.
#[derive(Debug, Clone)]
pub(crate) struct ClassInfo {
    pub(crate) name: String,
    pub(crate) shape: u32,
    pub(crate) abstract_: bool,
    pub(crate) has_ctor: bool,
}

/// Skeleton collection: shapes + method inventory (no IR yet).
/// Returns class ASTs in declaration order for define/lowering passes.
pub(crate) fn class_name(c: &Class<'_>) -> Result<String> {
    c.id.as_ref().map_or_else(
        || anyhow::bail!("anonymous classes unsupported in V0"),
        |id| Ok(id.name.as_str().to_string()),
    )
}
pub(crate) fn collect<'a>(
    gen: &mut Gen<'_>,
    classes: &[&'a Class<'a>],
) -> Result<HashMap<String, &'a Class<'a>>> {
    let mut out = HashMap::new();
    for c in classes {
        let name = class_name(c)?;
        if super::collections::is_reserved(&name) {
            anyhow::bail!("`{name}` is a reserved native class (Set/Map/Object/…)");
        }
        gen.claim(&name)?;
        if super::collections::is_reserved(&name) {
            anyhow::bail!("`{name}` is a reserved native class (Set/Map/Object/…)");
        }
        if c.heritage.is_some() {
            anyhow::bail!("class `{name}` uses extends (inheritance planned, not in V0)");
        }
        if out.contains_key(&name) {
            anyhow::bail!("duplicate class `{name}`");
        }

        // Params of the explicit ctor (for field-kind inference).
        let mut ctor_params: HashSet<String> = HashSet::new();
        let mut ctor_body: Option<&oxc_allocator::Vec<'_, Statement<'_>>> = None;
        for el in c.body.body.iter() {
            if let ClassElement::MethodDefinition(m) = el {
                if m.kind == MethodDefinitionKind::Constructor {
                    for p in m.value.params.items.iter() {
                        ctor_params.insert(binding_name(&p.pattern));
                    }
                    ctor_body = m.value.body.as_ref().map(|b| &b.statements);
                }
            }
        }

        // The shape id is known before fields are collected, so a
        // field may reference its own class (`next: Node`) — the
        // arena never collects, so cycles are memory-safe by
        // construction (no tracing GC needed to hold them).
        let own_id = gen.shapes.len() as u32;
        // Fields: property definitions first (declaration order)…
        let mut fields: Vec<shape::Field> = Vec::new();
        for el in c.body.body.iter() {
            match el {
                ClassElement::PropertyDefinition(p) => {
                    if !p.decorators.is_empty() {
                        anyhow::bail!("decorators unsupported in V0 (class `{name}`)");
                    }
                    if p.r#static {
                        anyhow::bail!("static fields unsupported in V0 (class `{name}`)");
                    }
                    if p.computed {
                        anyhow::bail!("computed field names unsupported in V0");
                    }
                    let fname = shape::prop_name(&p.key)?;
                    if fields.iter().any(|f| f.name == fname) {
                        anyhow::bail!("duplicate field `{fname}` in class `{name}`");
                    }
                    // Self-reference (`next: Node`) carries the own shape.
                    let self_ref = match &p.type_annotation {
                        Some(a) => match &a.type_annotation {
                            oxc_ast::ast::TSType::TSTypeReference(r) => {
                                match &r.type_name {
                                    oxc_ast::ast::TSTypeName::IdentifierReference(id)
                                        if id.name.as_str() == name =>
                                    {
                                        true
                                    }
                                    _ => false,
                                }
                            }
                            _ => false,
                        },
                        None => false,
                    };
                    let (kind, fshape) = if self_ref {
                        (ValKind::Obj, Some(own_id))
                    } else {
                        let kind = match (&p.type_annotation, &p.value) {
                            (Some(a), _) => match crate::types::from_ts_annotation(&a.type_annotation) {
                                crate::types::LangType::Number
                                | crate::types::LangType::Boolean
                                | crate::types::LangType::Unknown => ValKind::Num,
                                crate::types::LangType::NumberArray => ValKind::Arr,
                                other => {
                                    anyhow::bail!("field `{fname}` has unsupported type ({other:?})")
                                }
                            },
                            (None, Some(v)) => shape::infer_kind(gen, v, &ctor_params)?,
                            (None, None) => ValKind::Num,
                        };
                        (kind, None)
                    };
                    fields.push(shape::Field {
                        name: fname.clone(),
                        kind,
                        shape: fshape,
                    });
                }
                ClassElement::MethodDefinition(m) => {
                    if !m.decorators.is_empty() {
                        anyhow::bail!("decorators unsupported in V0 (class `{name}`)");
                    }
                    if m.r#static {
                        anyhow::bail!("static methods unsupported in V0 (class `{name}`)");
                    }
                    if m.computed {
                        anyhow::bail!("computed method names unsupported in V0");
                    }
                    if matches!(
                        m.kind,
                        MethodDefinitionKind::Get | MethodDefinitionKind::Set
                    ) {
                        anyhow::bail!("getters/setters unsupported in V0 (class `{name}`)");
                    }
                }
                _ => anyhow::bail!("static blocks / accessors unsupported in V0"),
            }
        }
        // …then `this.*` assignments in the ctor body (in order).
        if let Some(stmts) = ctor_body {
            for s in stmts.iter() {
                if let Statement::ExpressionStatement(es) = s {
                    if let Expression::AssignmentExpression(ae) = &es.expression {
                        if let AssignmentTarget::StaticMemberExpression(sm) = &ae.left {
                            if matches!(
                                &sm.object,
                                Expression::ThisExpression(_)
                            ) {
                                let fname = sm.property.name.as_str().to_string();
                                if !fields.iter().any(|f| f.name == fname) {
                                    let kind =
                                        shape::infer_kind(gen, &ae.right, &ctor_params)?;
                                    fields.push(shape::Field {
                                        name: fname,
                                        kind,
                                        shape: None,
                                    });
                                }
                            }
                        }
                    }
                }
            }
        }

        debug_assert_eq!(own_id, gen.shapes.len() as u32);
        let shape_id = own_id;
        gen.shapes.push(Shape {
            fields,
            class: Some(name.clone()),
        });
        gen.classes.insert(
            name.clone(),
            ClassInfo {
                name: name.clone(),
                shape: shape_id,
                abstract_: c.r#abstract,
                has_ctor: needs_ctor(c),
            },
        );
        out.insert(name, *c);
    }
    Ok(out)
}

/// Whether the class needs a ctor function: explicit constructor or any
/// field initializer (synthesized ctor runs the initializers).
fn needs_ctor(c: &Class<'_>) -> bool {
    c.body.body.iter().any(|el| match el {
        ClassElement::MethodDefinition(m) => m.kind == MethodDefinitionKind::Constructor,
        ClassElement::PropertyDefinition(p) => p.value.is_some() && !p.r#static,
        _ => false,
    })
}

/// Method inventory of one class AST (ctor + instance methods).
struct Methods<'a> {
    ctor: Option<&'a oxc_ast::ast::Function<'a>>,
    methods: Vec<(String, &'a oxc_ast::ast::Function<'a>)>,
}

fn inventory<'a>(c: &'a Class<'a>) -> Result<Methods<'a>> {
    let cname = c
        .id
        .as_ref()
        .map(|id| id.name.as_str().to_string())
        .unwrap_or_default();
    let mut ctor = None;
    let mut methods = Vec::new();
    for el in c.body.body.iter() {
        if let ClassElement::MethodDefinition(m) = el {
            let mname = shape::prop_name(&m.key)?;
            match m.kind {
                MethodDefinitionKind::Constructor => {
                    if ctor.is_some() {
                        anyhow::bail!("duplicate constructor in class `{cname}`");
                    }
                    ctor = Some(m.value.as_ref());
                }
                MethodDefinitionKind::Method => methods.push((mname, m.value.as_ref())),
                _ => anyhow::bail!("getters/setters unsupported in V0"),
            }
        }
    }
    Ok(Methods { ctor, methods })
}

pub(crate) fn mangled(class: &str, method: &str) -> String {
    format!("{class}${method}")
}

/// Declare ctor + method functions (`(this: ptr, ...f64) -> f64`).
pub(crate) fn declare(gen: &mut Gen<'_>, cname: &str, c: &Class<'_>) -> Result<()> {
    let inv = inventory(c)?;
    let ptr = gen.context.ptr_type(AddressSpace::default());
    let f64t = gen.context.f64_type();
    let declare_one = |fname: String, nparams: usize, is_async: bool| {
        if gen.module.get_function(&fname).is_some() {
            return;
        }
        let mut tys: Vec<BasicMetadataTypeEnum> = vec![ptr.into()];
        tys.extend((0..nparams).map(|_| BasicMetadataTypeEnum::from(f64t)));
        // Async methods return promise objects, like async functions.
        let ret: inkwell::types::BasicTypeEnum<'_> = if is_async {
            ptr.into()
        } else {
            f64t.into()
        };
        let fv = gen.module.add_function(
            &fname,
            match ret {
                inkwell::types::BasicTypeEnum::FloatType(ft) => ft.fn_type(&tys, false),
                inkwell::types::BasicTypeEnum::PointerType(pt) => pt.fn_type(&tys, false),
                _ => unreachable!("f64-or-ptr return"),
            },
            None,
        );
        gen.mark_nounwind(fv);
    };

    if inv.ctor.map_or(false, |f| f.r#async) {
        anyhow::bail!("async constructors unsupported (constructors run eagerly)");
    }
    if gen.classes.get(cname).expect("collected").has_ctor {
        let n = inv.ctor.map_or(0, |f| f.params.items.len());
        declare_one(mangled(cname, "ctor"), n, false);
    }
    for (mname, f) in inv.methods.iter() {
        declare_one(mangled(cname, mname), f.params.items.len(), f.r#async);
    }
    Ok(())
}

/// Define ctor + method bodies with `this` bound.
pub(crate) fn define(gen: &mut Gen<'_>, cname: &str, c: &Class<'_>) -> Result<()> {
    let inv = inventory(c)?;
    // Field initializers run first (JS semantics), then the ctor body.
    let shape_id = gen.classes.get(cname).expect("collected").shape;
    let has_ctor = gen.classes.get(cname).expect("collected").has_ctor;
    if has_ctor {
        // `None` ctor AST = synthesized (initializers only).
        define_with_this(
            gen,
            cname,
            shape_id,
            &mangled(cname, "ctor"),
            inv.ctor,
            Some(c),
        )?;
    }
    for (mname, f) in inv.methods.iter() {
        define_with_this(
            gen,
            cname,
            shape_id,
            &mangled(cname, mname),
            Some(f),
            None,
        )?;
    }
    Ok(())
}

fn define_with_this(
    gen: &mut Gen<'_>,
    cname: &str,
    shape_id: u32,
    fname: &str,
    f: Option<&oxc_ast::ast::Function<'_>>,
    class_ast: Option<&Class<'_>>,
) -> Result<()> {
    let fv = gen
        .module
        .get_function(fname)
        .ok_or_else(|| anyhow!("`{fname}` was not declared"))?;
    let entry = gen.context.append_basic_block(fv, "entry");
    let caller_block = gen.builder.get_insert_block();
    gen.builder.position_at_end(entry);

    let saved_vars = std::mem::take(&mut gen.vars);
    let saved_scopes = std::mem::take(&mut gen.scopes);
    let saved_this = gen.this_ptr.take();
    let saved_shape = gen.this_shape.take();
    let saved_escaped = std::mem::take(&mut gen.escaped);
    let saved_using = std::mem::take(&mut gen.using_stack);
    let saved_async = gen.async_cx.replace(f.map_or(false, |x| x.r#async));
    // Fresh method frame: outer try/return state never applies (throws
    // propagate via the flag; `this` is rebound below).
    let saved_try = std::mem::take(&mut gen.try_frames);
    let saved_ret_slot = gen.ret_slot.take();
    let saved_ret_through = gen.ret_through_bb.take();
    gen.push_scope();

    let this = fv
        .get_nth_param(0)
        .ok_or_else(|| anyhow!("`{fname}` missing this"))?;
    let this_ptr = match this {
        inkwell::values::BasicValueEnum::PointerValue(p) => p,
        other => anyhow::bail!("this is not ptr: {other:?}"),
    };
    gen.this_ptr = Some(this_ptr);
    gen.this_shape = Some(shape_id);

    if let Some(f) = f {
        for (i, p) in f.params.items.iter().enumerate() {
            let pname = binding_name(&p.pattern);
            let alloca = gen.alloca_entry(&pname)?;
            let param = fv
                .get_nth_param(i as u32 + 1)
                .ok_or_else(|| anyhow!("missing param {i} for {cname}"))?;
            gen.builder
                .build_store(alloca, param)
                .map_err(|e| anyhow!("store param {pname}: {e:?}"))?;
            gen.declare_var(pname, Gen::num_slot(alloca));
        }
    }

    // Field initializers precede the ctor body (skipped for methods).
    if let Some(c) = class_ast {
        for el in c.body.body.iter() {
            if let ClassElement::PropertyDefinition(p) = el {
                if p.r#static {
                    continue;
                }
                if let Some(init) = &p.value {
                    let fname = shape::prop_name(&p.key)?;
                    // Field initializers land in heap state — no promotion.
                    let v = gen.with_stack_hint(false, |g| g.compile_expression(init))?;
                    store_this_field(gen, shape_id, this_ptr, &fname, v)?;
                }
            }
        }
    }

    if let Some(f) = f {
        if let Some(body) = &f.body {
            for stmt in body.statements.iter() {
                super::escape_scan_stmt(stmt, &mut gen.escaped);
            }
            for stmt in body.statements.iter() {
                gen.compile_statement(stmt)?;
                if !gen.needs_terminator() {
                    break;
                }
            }
        }
    }
    if gen.needs_terminator() {
        gen.dispose_to(0)?;
        if f.map_or(false, |x| x.r#async) {
            let zero = gen.const_f64(0.0);
            match super::promise::new_resolved(gen, zero)? {
                super::Val::Obj { ptr, .. } => {
                    gen.builder
                        .build_return(Some(&ptr))
                        .map_err(|e| anyhow!("implicit return in {fname}: {e:?}"))?;
                }
                _ => unreachable!("new_resolved returns objects"),
            }
        } else {
            let zero = gen.const_f64(0.0);
            gen.builder
                .build_return(Some(&zero))
                .map_err(|e| anyhow!("implicit return in {fname}: {e:?}"))?;
        }
    }

    gen.pop_scope();
    gen.vars = saved_vars;
    gen.scopes = saved_scopes;
    gen.this_ptr = saved_this;
    gen.this_shape = saved_shape;
    gen.escaped = saved_escaped;
    gen.using_stack = saved_using;
    gen.async_cx = saved_async;
    gen.try_frames = saved_try;
    gen.ret_slot = saved_ret_slot;
    gen.ret_through_bb = saved_ret_through;
    if let Some(bb) = caller_block {
        gen.builder.position_at_end(bb);
    }
    Ok(())
}

fn store_this_field<'ctx>(
    gen: &mut Gen<'ctx>,
    shape_id: u32,
    this_ptr: PointerValue<'ctx>,
    fname: &str,
    v: Val<'ctx>,
) -> Result<()> {
    let shape = gen.shapes[shape_id as usize].clone();
    let idx = shape.index(fname).ok_or_else(|| {
        anyhow!("field `{fname}` not in class shape (compiler bug)")
    })?;
    if shape.fields[idx].kind != val_kind_of(&v) {
        anyhow::bail!("field `{fname}` kind mismatch in initializer");
    }
    // Object fields are monomorphic: the stored shape must match
    // (this is what makes `next: Node` cycles sound).
    if let Val::Obj { shape: vs, .. } = &v {
        if Some(*vs) != shape.fields[idx].shape {
            anyhow::bail!("field `{fname}` shape mismatch (monomorphic fields)");
        }
    }
    let struct_ty = shape.llvm_ty(gen);
    let fp = shape::field_ptr(gen, struct_ty, this_ptr, idx as u32, "ctor.field")?;
    match v {
        Val::Num(f) => {
            gen.builder
                .build_store(fp, f)
                .map_err(|e| anyhow!("field store: {e:?}"))?;
        }
        Val::Arr(p) | Val::Obj { ptr: p, .. } | Val::Str(p) | Val::Func(p) => {
            gen.builder
                .build_store(fp, p)
                .map_err(|e| anyhow!("field store: {e:?}"))?;
        }
    }
    Ok(())
}

fn val_kind_of(v: &Val<'_>) -> ValKind {
    match v {
        Val::Num(_) => ValKind::Num,
        Val::Arr(_) => ValKind::Arr,
        Val::Obj { .. } => ValKind::Obj,
        Val::Str(_) => ValKind::Str,
        Val::Func(_) => ValKind::Func,
    }
}

/// Lower `new C(args)` — alloc + zero-fill + ctor.
/// Ensure the synthesized builtin `Error`-family shape exists, returning
/// its shape id. Shared with `lower_new_error` so `catch` payload shapes
/// resolve even before any `new Error()` is lowered.
pub(crate) fn ensure_error_shape(gen: &mut Gen<'_>, cname: &str) -> u32 {
    if let Some(info) = gen.classes.get(cname) {
        return info.shape;
    }
    let shape_id = gen.shapes.len() as u32;
    gen.shapes.push(shape::Shape {
        fields: vec![
            shape::Field {
                name: "message".to_string(),
                kind: ValKind::Str,
                shape: None,
            },
            shape::Field {
                name: "name".to_string(),
                kind: ValKind::Str,
                shape: None,
            },
        ],
        class: Some(cname.to_string()),
    });
    gen.classes.insert(
        cname.to_string(),
        ClassInfo {
            name: cname.to_string(),
            shape: shape_id,
            abstract_: false,
            has_ctor: false,
        },
    );
    gen.prune_notes
        .push(format!("synthesized builtin class `{cname}`"));
    shape_id
}

/// Builtin `Error` family: `{name: "TypeError", message: "..."}`.
/// `new Error()` / `new Error(x)` (ToString(x)); extra args ignored.
/// Registered in the class table on first use (shape shared after).
pub(crate) fn lower_new_error<'ctx>(
    gen: &mut Gen<'ctx>,
    cname: &str,
    args: &[oxc_ast::ast::Argument<'_>],
) -> Result<Val<'ctx>> {
    if args.len() > 1 {
        anyhow::bail!("new {cname}() takes 0–1 arguments");
    }
    let shape_id = match gen.classes.get(cname) {
        Some(info) => info.shape,
        None => ensure_error_shape(gen, cname),
    };
    let struct_ty = gen.shapes[shape_id as usize].llvm_ty(gen);
    let size = struct_ty.size_of().expect("error sized");
    let base = heap::ts_alloc(gen, size, "new.error")?;
    // message = ToString(arg0 ?? "").
    let msg = match args.first() {
        Some(a) => {
            let e = argument_to_expression(a)?;
            let v = gen.compile_expression(e)?;
            crate::codegen::strvals::to_str_ptr(gen, v)?
        }
        None => crate::codegen::strvals::lower_literal_raw(gen, "")?,
    };
    let msg_p = shape::field_ptr(gen, struct_ty, base, 0, "err.msg.p")?;
    gen.builder
        .build_store(msg_p, msg)
        .map_err(|e| anyhow!("error store: {e:?}"))?;
    let name_p = shape::field_ptr(gen, struct_ty, base, 1, "err.name.p")?;
    let name_s = crate::codegen::strvals::lower_literal_raw(gen, cname)?;
    gen.builder
        .build_store(name_p, name_s)
        .map_err(|e| anyhow!("error store: {e:?}"))?;
    Ok(Val::Obj { ptr: base, shape: shape_id })
}

pub(crate) fn lower_new<'ctx>(
    gen: &mut Gen<'ctx>,
    cname: &str,
    args: &[oxc_ast::ast::Argument<'_>],
) -> Result<Val<'ctx>> {
    // Builtin `Error` (and friends): synthesized `{name, message}` shape,
    // registered once in the class table so field access, `catch` payload
    // shapes, and `toString` all work uniformly with user classes.
    if matches!(cname, "Error" | "TypeError" | "RangeError" | "SyntaxError") {
        return lower_new_error(gen, cname, args);
    }
    let info = gen
        .classes
        .get(cname)
        .ok_or_else(|| anyhow!("`{cname}` is not a class (cannot new)"))?
        .clone();
    if info.abstract_ {
        anyhow::bail!("cannot instantiate abstract class `{cname}`");
    }
    let shape = gen.shapes[info.shape as usize].clone();
    let struct_ty = shape.llvm_ty(gen);
    let size = struct_ty.size_of().expect("class struct is sized");
    let base = heap::ts_alloc(gen, size, "new")?;

    // Deterministic zero-fill (no uninitialized reads, ever).
    for (i, field) in shape.fields.iter().enumerate() {
        let fp = shape::field_ptr(gen, struct_ty, base, i as u32, "new.zero")?;
        match field.kind {
            ValKind::Num => {
                gen.builder
                    .build_store(fp, gen.context.f64_type().const_float(0.0))
                    .map_err(|e| anyhow!("zero-fill: {e:?}"))?;
            }
            ValKind::Arr | ValKind::Obj | ValKind::Str | ValKind::Func => {
                gen.builder
                    .build_store(
                        fp,
                        gen.context.ptr_type(AddressSpace::default()).const_null(),
                    )
                    .map_err(|e| anyhow!("zero-fill: {e:?}"))?;
            }
        }
    }

    if let Some(ctor_name) = info.has_ctor.then(|| mangled(cname, "ctor")) {
        let ctor = gen
            .module
            .get_function(&ctor_name)
            .ok_or_else(|| anyhow!("`{ctor_name}` was not declared"))?;
        let expected = ctor.count_params() - 1;
        if args.len() != expected as usize {
            anyhow::bail!(
                "arity mismatch constructing `{cname}`: expected {expected}, got {}",
                args.len()
            );
        }
        let mut call_args: Vec<inkwell::values::BasicMetadataValueEnum> =
            vec![base.into()];
        for a in args.iter() {
            let e = super::argument_to_expression(a)?;
            call_args.push(expect_num(gen.compile_expression(e)?, "ctor arg")?.into());
        }
        gen.builder
            .build_call(ctor, &call_args, "ctor")
            .map_err(|e| anyhow!("ctor call: {e:?}"))?;
        if gen.method_may_throw.contains(&ctor_name) {
            gen.emit_throw_check()?;
        }
    } else if !args.is_empty() {
        anyhow::bail!("class `{cname}` takes no constructor arguments");
    }
    Ok(Val::Obj {
        ptr: base,
        shape: info.shape,
    })
}

/// Lower `obj.method(args)` with a statically-known class (direct call).
pub(crate) fn lower_method_call<'ctx>(
    gen: &mut Gen<'ctx>,
    base: PointerValue<'ctx>,
    shape_id: u32,
    method: &str,
    args: &[oxc_ast::ast::Argument<'_>],
) -> Result<Val<'ctx>> {
    let shape = gen.shapes[shape_id as usize].clone();
    let cname = shape.class.ok_or_else(|| {
        anyhow!("`{method}` is not a class method (object literal has no methods)")
    })?;
    let mv_name = mangled(&cname, method);
    let mv = gen.module.get_function(&mv_name).ok_or_else(|| {
        anyhow!("class `{cname}` has no method `{method}`")
    })?;
    let expected = mv.count_params() - 1;
    if args.len() != expected as usize {
        anyhow::bail!(
            "arity mismatch calling `{cname}.{method}`: expected {expected}, got {}",
            args.len()
        );
    }
    let mut call_args: Vec<inkwell::values::BasicMetadataValueEnum> = vec![base.into()];
    for a in args.iter() {
        let e = super::argument_to_expression(a)?;
        call_args.push(expect_num(gen.compile_expression(e)?, "method arg")?.into());
    }
    let call = gen
        .builder
        .build_call(mv, &call_args, "mcall")
        .map_err(|e| anyhow!("method call: {e:?}"))?;
    // Throwing methods route onward (methods never hold try frames —
    // `try` inside methods is planned separately).
    if gen.method_may_throw.contains(&mv_name) {
        gen.emit_throw_check()?;
    }
    match call.try_as_basic_value().basic() {
        Some(BasicValueEnum::FloatValue(f)) => Ok(Val::Num(f)),
        other => anyhow::bail!("method did not return f64: {other:?}"),
    }
}

/// Collect calls from method bodies + field initializers (reachability
/// roots: functions used only from methods must not be pruned).
pub(crate) fn collect_calls(c: &Class<'_>, out: &mut HashSet<String>) {
    for el in c.body.body.iter() {
        match el {
            ClassElement::MethodDefinition(m) => {
                if let Some(body) = &m.value.body {
                    for s in body.statements.iter() {
                        super::collect_calls_stmt(s, out);
                    }
                }
            }
            ClassElement::PropertyDefinition(p) => {
                if let Some(v) = &p.value {
                    super::collect_calls_expr(v, out);
                }
            }
            _ => {}
        }
    }
}

/// Collect heap-escaping bindings from method bodies + field
/// initializers (autofree analysis input).
pub(crate) fn collect_escapes(c: &Class<'_>, out: &mut std::collections::HashSet<String>) {
    for el in c.body.body.iter() {
        match el {
            ClassElement::MethodDefinition(m) => {
                if let Some(body) = &m.value.body {
                    for s in body.statements.iter() {
                        super::escape_scan_stmt(s, out);
                    }
                }
            }
            ClassElement::PropertyDefinition(p) => {
                if let Some(v) = &p.value {
                    super::escape_scan_expr(v, false, out);
                }
            }
            _ => {}
        }
    }
}
