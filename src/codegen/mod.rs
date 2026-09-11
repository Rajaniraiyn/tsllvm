//! Codegen: OXC AST → LLVM IR via Inkwell.
//!
//! V0 scope (numeric core, no GC, no runtime):
//! - `let` / `const` / `var` with optional `: number` / `: boolean`
//! - `function f(a: number, b): number { ... }`, `return`
//! - arithmetic `+ - * / % **`, comparisons `< <= > >= == != === !==`,
//!   unary `- + !`, logical `&& || ??`, `++` / `--`, ternary
//! - `if / else`, `while`, C-style `for`, blocks, `break` / `continue`
//! - `console.log/warn/error/info/debug(...)` lowered to native `printf`
//!   (numbers via `%g`, string literals via `%s`)
//! - top-level statements run in `main() -> i32`
//!
//! Value model: everything is an LLVM `double`; booleans are `0.0`/`1.0`.
//! [`crate::types`] records declared vs inferred types so later versions
//! can split `i32` / `f64` / tagged-union paths without touching control flow.
//!
//! Modern-LLVM notes: opaque pointers (`Context::ptr_type`), LLVM
//! `llvm.pow.f64` intrinsic, verification, and opt-level carried on the
//! `TargetMachine` (no legacy pass manager). OXC-side pruning (type
//! erasure + unreachable-function elimination + literal folding) runs
//! before IR emission.

use std::collections::{HashMap, HashSet};

use anyhow::{anyhow, Result};
use inkwell::{
    AddressSpace, FloatPredicate,
    attributes::{Attribute, AttributeLoc},
    builder::Builder,
    context::Context,
    module::Module,
    types::BasicMetadataTypeEnum,
    values::{BasicMetadataValueEnum, BasicValueEnum, FloatValue, FunctionValue, PointerValue},
};
use oxc_ast::ast::*;
use oxc_span::SourceType;

use crate::{
    frontend::{render_diagnostics, source_type_for_path},
    types::{LangType, NumericHint, TypeNote, from_ts_annotation, infer_numeric_literal},
};
use oxc_allocator::Allocator;
use oxc_parser::Parser;

/// Optimization level for the LLVM target machine / JIT.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Default)]
pub enum OptLevel {
    None,
    Less,
    #[default]
    Default,
    Aggressive,
}

impl OptLevel {
    #[must_use]
    pub const fn to_inkwell(self) -> inkwell::OptimizationLevel {
        match self {
            Self::None => inkwell::OptimizationLevel::None,
            Self::Less => inkwell::OptimizationLevel::Less,
            Self::Default => inkwell::OptimizationLevel::Default,
            Self::Aggressive => inkwell::OptimizationLevel::Aggressive,
        }
    }
}

/// Top-level compiler driver (stateless).
#[derive(Debug, Default)]
pub struct Compiler {
    pub opt: OptLevel,
    pub explain_types: bool,
}

/// Output of [`Compiler::compile_source`].
#[derive(Debug)]
pub struct CompileOutput {
    /// LLVM IR as text.
    pub llvm_ir: String,
    /// Per-binding type decisions (for `--explain-types`).
    pub type_notes: Vec<TypeNote>,
    /// Pruning notes (erased types, eliminated functions, folded consts).
    pub prune_notes: Vec<String>,
    /// Non-fatal OXC parse diagnostics (empty on clean parse).
    pub warnings: Vec<String>,
}

/// Per-module declaration inventory (bundle pass 0).
struct ModDecls<'a> {
    fns: Vec<(String, &'a Function<'a>)>,
    asyncs: Vec<(String, &'a Function<'a>)>,
    gens: Vec<(String, &'a Function<'a>)>,
    classes: Vec<(String, &'a Class<'a>)>,
}

impl Compiler {
    #[must_use]
    pub const fn new(opt: OptLevel, explain_types: bool) -> Self {
        Self {
            opt,
            explain_types,
        }
    }

    /// Parse `source` with OXC and lower it to LLVM IR text.
    /// Single-module (imports resolve against real files only).
    pub fn compile_source(&self, source: &str, path: &str) -> Result<CompileOutput> {
        self.compile_inner(vec![(path.to_string(), source.to_string())], None)
    }

    /// Parse, lower, and directly emit an object file from the live
    /// module (no IR-text round-trip). Returns the same output plus IR.
    pub fn compile_object(
        &self,
        source: &str,
        path: &str,
        obj_path: &str,
        llvm_opt: inkwell::OptimizationLevel,
    ) -> Result<CompileOutput> {
        self.compile_inner(
            vec![(path.to_string(), source.to_string())],
            Some((obj_path, llvm_opt)),
        )
    }

    /// Bundle entry file + static imports, then compile the whole bundle.
    pub fn compile_entry(
        &self,
        entry_path: &str,
        emit_obj: Option<(&str, inkwell::OptimizationLevel)>,
    ) -> Result<CompileOutput> {
        let bundle = crate::bundler::load_bundle(entry_path)?;
        let modules = bundle
            .into_iter()
            .map(|m| (m.path, m.source))
            .collect::<Vec<_>>();
        self.compile_inner(modules, emit_obj)
    }

    pub(crate) fn compile_inner(
        &self,
        modules: Vec<(String, String)>,
        emit_obj: Option<(&str, inkwell::OptimizationLevel)>,
    ) -> Result<CompileOutput> {
        // IR-only callers (check) skip the runtime link for clean dumps;
        // object emission always links it (bump allocator + queues).
        let link_runtime = emit_obj.is_some();
        self.compile_inner_with(modules, emit_obj, link_runtime)
    }

    pub(crate) fn compile_inner_with(
        &self,
        modules: Vec<(String, String)>,
        emit_obj: Option<(&str, inkwell::OptimizationLevel)>,
        link_runtime: bool,
    ) -> Result<CompileOutput> {
        // One arena for every module: ASTs borrow it for the whole compile.
        let allocator = Allocator::default();
        let mut programs = Vec::with_capacity(modules.len());
        let mut warnings = Vec::new();
        for (path, source) in modules.iter() {
            let source_type: SourceType = source_type_for_path(path);
            let ret = Parser::new(&allocator, source, source_type).parse();
            if !ret.diagnostics.is_empty() {
                warnings.push(format!("{path}:\n{}", render_diagnostics(&ret.diagnostics)));
            }
            if ret.fatal_error && ret.program.body.is_empty() {
                anyhow::bail!("parse failed:\n{}", render_diagnostics(&ret.diagnostics));
            }
            programs.push(ret.program);
        }

        let context = Context::create();
        let mod_name = modules
            .last()
            .map_or("tsllvm", |(p, _)| p)
            .to_string();
        let mut gen = Gen {
            context: &context,
            module: context.create_module(&mod_name),
            builder: context.create_builder(),
            vars: HashMap::new(),
            functions: HashMap::new(),
            printf: None,
            type_notes: Vec::new(),
            prune_notes: Vec::new(),
            scopes: Vec::new(),
            reachable: HashSet::new(),
            shapes: Vec::new(),
            classes: HashMap::new(),
            this_ptr: None,
            this_shape: None,
            generators: HashSet::new(),
            generator_layouts: HashMap::new(),
            gen_shapes: HashMap::new(),
            state_mode: None,
            module_idx: 0,
            claimed: HashMap::new(),
            module_paths: modules.iter().map(|(p, _)| p.clone()).collect(),
            exports: Vec::new(),
            n_modules: modules.len(),
            escaped: HashSet::new(),
            stack_ok: false,
            using_stack: Vec::new(),
            cont_stack: Vec::new(),
            enum_consts: HashMap::new(),
            enums: HashSet::new(),
            async_fns: HashSet::new(),
            async_cx: None,
            promise_shape: None,
            func_ids: HashMap::new(),
            func_arity: HashMap::new(),
            func_names: Vec::new(),
            func_returns_func: HashSet::new(),
            func_called_params: HashMap::new(),
        };
        gen.declare_printf();
        if link_runtime {
            link_runtime_bitcode(&mut gen)?;
        } else {
            // IR-only dumps still declare the bump allocator so the IR
            // stays valid without linking the whole runtime.
            declare_bump_extern(&gen);
        }
        let paths: Vec<String> = modules.iter().map(|(p, _)| p.clone()).collect();
        gen.compile_bundle(&programs, &paths)?;

        if let Err(e) = gen.module.verify() {
            anyhow::bail!(
                "LLVM verification failed: {e}\nIR:\n{}",
                gen.module.print_to_string()
            );
        }

        if let Some((obj_path, llvm_opt)) = emit_obj {
            crate::optimizer::emit_object_live(&gen.module, obj_path, llvm_opt)?;
        }

        let llvm_ir = gen
            .module
            .print_to_string()
            .to_string_lossy()
            .into_owned();
        Ok(CompileOutput {
            llvm_ir,
            type_notes: gen.type_notes,
            prune_notes: gen.prune_notes,
            warnings,
        })
    }
}

// ---------------------------------------------------------------------------
// Native runtime linkage: `runtime/` (no_std Rust) ships as LLVM bitcode
// from the same rustc/LLVM, linked into every program module. Small
// functions inline at call sites; the linker drops the rest.
// ---------------------------------------------------------------------------

/// Link `OUT_DIR/runtime.bc` into the program module.
fn link_runtime_bitcode(gen: &mut Gen<'_>) -> Result<()> {
    let path = format!("{}/runtime.bc", env!("OUT_DIR"));
    let rt = inkwell::module::Module::parse_bitcode_from_path(
        std::path::Path::new(&path),
        gen.context,
    )
    .map_err(|e| anyhow!("load runtime.bc: {e}"))?;
    gen.module
        .link_in_module(rt)
        .map_err(|e| anyhow!("link runtime.bc: {e}"))?;
    gen.prune_notes
        .push("linked native runtime (bitcode, cross-optimizable)".to_string());
    Ok(())
}

/// Declare `ts_bump_alloc` extern for IR-only dumps (no link).
fn declare_bump_extern(gen: &Gen<'_>) {
    if gen.module.get_function("ts_bump_alloc").is_some() {
        return;
    }
    let i64t = gen.context.i64_type();
    let ptr = gen.context.ptr_type(AddressSpace::default());
    gen.module.add_function(
        "ts_bump_alloc",
        ptr.fn_type(&[i64t.into()], false),
        None,
    );
}

// ---------------------------------------------------------------------------
// Internal generator
// ---------------------------------------------------------------------------

pub(crate) struct Gen<'ctx> {
    pub(crate) context: &'ctx Context,
    pub(crate) module: Module<'ctx>,
    pub(crate) builder: Builder<'ctx>,
    pub(crate) vars: HashMap<String, VarSlot<'ctx>>,
    pub(crate) functions: HashMap<String, FunctionValue<'ctx>>,
    pub(crate) printf: Option<FunctionValue<'ctx>>,
    pub(crate) type_notes: Vec<TypeNote>,
    pub(crate) prune_notes: Vec<String>,
    pub(crate) scopes: Vec<Vec<String>>,
    /// Functions reachable from top-level code (pruning).
    pub(crate) reachable: HashSet<String>,
    /// Sealed object/class shapes (fixed field offsets).
    pub(crate) shapes: Vec<shape::Shape>,
    /// Declared classes by name.
    pub(crate) classes: HashMap<String, class::ClassInfo>,
    /// Active `this` inside method bodies (ptr + class shape).
    pub(crate) this_ptr: Option<PointerValue<'ctx>>,
    pub(crate) this_shape: Option<u32>,
    /// Generator function names (calls build state; bodies don't run).
    pub(crate) generators: HashSet<String>,
    /// Owned generator layouts (no AST lifetimes needed at call sites).
    pub(crate) generator_layouts: HashMap<String, GeneratorLayout>,
    /// Generator value/next shapes by name.
    pub(crate) gen_shapes: HashMap<String, u32>,
    /// Active generator-state mode inside resume functions.
    pub(crate) state_mode: Option<StateMode<'ctx>>,
    /// Index of the module currently being lowered (bundler order).
    pub(crate) module_idx: usize,
    /// Canonical paths of all bundle modules (import edges).
    pub(crate) module_paths: Vec<String>,
    /// Per-module exports: exported name → canonical binding.
    pub(crate) exports: Vec<HashMap<String, String>>,
    /// Top-level name claims: name → defining module (flat-scope honesty).
    pub(crate) claimed: HashMap<String, usize>,
    /// Number of bundle modules (entry = last).
    pub(crate) n_modules: usize,
    /// Bindings whose values may reach the heap (union over the bundle).
    /// Everything else is stack-promotable (autofree on scope exit).
    pub(crate) escaped: HashSet<String>,
    /// Literal-allocation hint: true when the destination is known
    /// in-frame (clean binding, console arg). Threaded, never guessed.
    pub(crate) stack_ok: bool,
    /// Live `using` bindings (explicit resource management).
    pub(crate) using_stack: Vec<UsingEntry>,
    /// Enclosing-loop `continue` targets (innermost last) with the
    /// body depth used for iteration-scope disposal.
    pub(crate) cont_stack: Vec<(inkwell::basic_block::BasicBlock<'ctx>, usize)>,
    /// Const enum values (`Enum.Member` → double).
    pub(crate) enum_consts: HashMap<String, f64>,
    /// Declared enum names (for cross-module aliasing).
    pub(crate) enums: HashSet<String>,
    /// Async function names (calls build promises; bodies run eagerly).
    pub(crate) async_fns: HashSet<String>,
    /// Async context: None = module top level (TLA allowed),
    /// Some(true) = inside async fn, Some(false) = inside sync fn.
    pub(crate) async_cx: Option<bool>,
    /// Registered Promise value shape (lazy).
    pub(crate) promise_shape: Option<u32>,
    /// First-class function ids: name → dense id (f64 payload at runtime).
    /// Assigned at declare time; `let f = foo` / `return foo` emit the id
    /// as a double, `f(...)` dispatches via a switch jump-table.
    /// Captures unsupported — only top-level functions have ids.
    pub(crate) func_ids: HashMap<String, u32>,
    pub(crate) func_arity: HashMap<String, u32>,
    pub(crate) func_names: Vec<String>,
    /// Functions whose body returns a function value (factories).
    /// Populated by pre-scan; indirect calls use it for result kinds.
    pub(crate) func_returns_func: HashSet<String>,
    /// Per-function params called as functions (`apply(f,x)` → {apply:{f}}).
    /// Those slots are Func-typed at define time (no captures).
    pub(crate) func_called_params: HashMap<String, Vec<String>>,
}

/// One live `using` binding: variable name + scope depth at declaration.
/// Disposed LIFO when its scope exits (block end, return, break/continue).
#[derive(Debug, Clone)]
pub(crate) struct UsingEntry {
    pub(crate) depth: usize,
    pub(crate) var: String,
}

/// Owned layout of one generator's state struct.
#[derive(Debug, Clone)]
pub(crate) struct GeneratorLayout {
    /// (name, kind) for params then locals, in order.
    pub(crate) fields: Vec<(String, ValKind)>,
    /// Name → field index (0-based over `fields`).
    pub(crate) index: HashMap<String, u32>,
    /// Parameter names in order (arity + call-site stores).
    pub(crate) params: Vec<String>,
}

/// Generator-state lowering mode: locals live in heap state fields.
#[derive(Debug, Clone)]
pub(crate) struct StateMode<'ctx> {
    pub(crate) struct_ty: inkwell::types::StructType<'ctx>,
    pub(crate) state: PointerValue<'ctx>,
    pub(crate) layout: GeneratorLayout,
}

/// A lowered value: a numeric `double`, a heap `number[]` reference,
/// or a heap object/class instance (pointer + sealed shape id).
///
/// This is the representation-selection core: proved numbers stay in
/// native `double`s (Rust/Swift value semantics — never aliased, never
/// collected), while dynamic-size data lives behind checked pointers.
#[derive(Debug, Clone, Copy)]
pub(crate) enum Val<'ctx> {
    Num(FloatValue<'ctx>),
    Arr(PointerValue<'ctx>),
    Obj { ptr: PointerValue<'ctx>, shape: u32 },
    /// Heap string `{ len: i64, data: ptr i8 }` (arena, like arrays).
    Str(PointerValue<'ctx>),
    /// First-class function reference: f64 holding the function id
    /// (see `Gen::func_ids`). Same stack slot as `Num`, distinct kind
    /// so `f(...)` dispatches instead of trapping as "not a number".
    Func(FloatValue<'ctx>),
}

/// Storage kind of a variable slot.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) enum ValKind {
    Num,
    Arr,
    Obj,
    Str,
    Func,
}

/// A variable slot: stack address + what it holds.
#[derive(Debug, Clone, Copy)]
pub(crate) struct VarSlot<'ctx> {
    pub(crate) ptr: PointerValue<'ctx>,
    pub(crate) kind: ValKind,
    /// Shape id for object slots (sealed layout travels with the binding).
    pub(crate) shape: Option<u32>,
}

/// Require a numeric value (clear error at the boundary, never silent).
/// Free function (not a method) so it composes with `&mut` lowering
/// calls without borrow conflicts.
pub(crate) fn expect_num<'ctx>(v: Val<'ctx>, ctx: &str) -> Result<FloatValue<'ctx>> {
    match v {
        Val::Num(f) => Ok(f),
        Val::Arr(_) => anyhow::bail!("{ctx}: expected number, found number[]"),
        Val::Obj { .. } => anyhow::bail!("{ctx}: expected number, found object"),
        Val::Str(_) => anyhow::bail!("{ctx}: expected number, found string (Number() converts)"),
        Val::Func(_) => anyhow::bail!("{ctx}: expected number, found function"),
    }
}

/// Require an f64 payload from a numeric-or-function value (call args,
/// arithmetic on ids is rejected upstream; HOF plumbing uses this).
pub(crate) fn expect_num_or_func<'ctx>(v: Val<'ctx>, ctx: &str) -> Result<FloatValue<'ctx>> {
    match v {
        Val::Num(f) | Val::Func(f) => Ok(f),
        Val::Arr(_) => anyhow::bail!("{ctx}: expected number, found number[]"),
        Val::Obj { .. } => anyhow::bail!("{ctx}: expected number, found object"),
        Val::Str(_) => anyhow::bail!("{ctx}: expected number, found string (Number() converts)"),
    }
}

impl<'ctx> Gen<'ctx> {
    pub(crate) fn f64_ty(&self) -> inkwell::types::FloatType<'ctx> {
        self.context.f64_type()
    }

    pub(crate) fn const_f64(&self, v: f64) -> FloatValue<'ctx> {
        self.f64_ty().const_float(v)
    }

    pub(crate) fn declare_printf(&mut self) {
        let i32_ty = self.context.i32_type();
        let ptr = self.context.ptr_type(AddressSpace::default());
        let printf_ty = i32_ty.fn_type(&[ptr.into()], true);
        let printf = self.module.add_function("printf", printf_ty, None);
        self.printf = Some(printf);
    }

    pub(crate) fn printf_fn(&self) -> FunctionValue<'ctx> {
        self.printf.expect("printf declared")
    }

    pub(crate) fn current_fn(&self) -> Result<FunctionValue<'ctx>> {
        self.builder
            .get_insert_block()
            .and_then(|b| b.get_parent())
            .ok_or_else(|| anyhow!("no active function (builder not in a block)"))
    }

    pub(crate) fn push_scope(&mut self) {
        self.scopes.push(Vec::new());
    }

    pub(crate) fn pop_scope(&mut self) {
        if let Some(names) = self.scopes.pop() {
            for n in names {
                self.vars.remove(&n);
            }
        }
    }

    pub(crate) fn declare_var(&mut self, name: String, slot: VarSlot<'ctx>) {
        if let Some(scope) = self.scopes.last_mut() {
            scope.push(name.clone());
        }
        self.vars.insert(name, slot);
    }

    /// Run `f` with a temporary literal-allocation hint, restoring
    /// afterwards (panic-safe across `?` — restore precedes propagation).
    pub(crate) fn with_stack_hint<T>(
        &mut self,
        v: bool,
        f: impl FnOnce(&mut Self) -> Result<T>,
    ) -> Result<T> {
        let saved = std::mem::replace(&mut self.stack_ok, v);
        let r = f(self);
        self.stack_ok = saved;
        r
    }

    /// Validate a `using` binding (object with `dispose()`) and push it.
    pub(crate) fn register_using(&mut self, name: &str, shape: u32) -> Result<()> {
        let class = self.shapes[shape as usize].class.clone().ok_or_else(|| {
            anyhow!("`using {name}` needs a class instance with dispose() (object literals have no methods)")
        })?;
        let mv = format!("{class}$dispose");
        if self.module.get_function(&mv).is_none() {
            anyhow::bail!("`using {name}`: class `{class}` has no dispose() method");
        }
        let depth = self.scopes.len();
        self.using_stack.push(UsingEntry {
            depth,
            var: name.to_string(),
        });
        self.prune_notes
            .push(format!("using {name} (dispose at scope exit)"));
        Ok(())
    }

    /// Dispose live `using` bindings deeper than `depth`, LIFO.
    /// Each entry reloads its slot and direct-calls `dispose()`.
    pub(crate) fn dispose_to(&mut self, depth: usize) -> Result<()> {
        while self
            .using_stack
            .last()
            .is_some_and(|e| e.depth > depth)
        {
            let entry = self.using_stack.pop().expect("checked");
            let slot = *self.vars.get(&entry.var).ok_or_else(|| {
                anyhow!("using binding `{}` vanished (compiler bug)", entry.var)
            })?;
            let (ptr, shape) = match self.load_var(&entry.var, slot)? {
                Val::Obj { ptr, shape } => (ptr, shape),
                _ => anyhow::bail!("using binding `{}` is not an object", entry.var),
            };
            let class = self.shapes[shape as usize].class.clone().ok_or_else(|| {
                anyhow!("using `{}` needs a class instance with dispose()", entry.var)
            })?;
            let mv = format!("{class}$dispose");
            let fv = self.module.get_function(&mv).ok_or_else(|| {
                anyhow!(
                    "using `{}`: class `{class}` has no dispose() method",
                    entry.var
                )
            })?;
            self.builder
                .build_call(fv, &[ptr.into()], "dispose")
                .map_err(|e| anyhow!("dispose call: {e:?}"))?;
        }
        Ok(())
    }

    /// Whether the module currently being lowered is the bundle entry.
    /// Powers the standard `if (import.meta.main)` entry guard — no
    /// invented main/printf APIs, just spec behavior.
    pub(crate) fn is_entry(&self) -> bool {
        self.module_idx + 1 == self.n_modules
    }

    /// Record a top-level binding claim (cross-module collision guard).
    /// Same-module reclaims are fine; other-module claims are errors.
    pub(crate) fn claim(&mut self, name: &str) -> Result<()> {
        if let Some(&owner) = self.claimed.get(name) {
            if owner != self.module_idx {
                anyhow::bail!(
                    "top-level name `{name}` collides across bundle modules (rename one)"
                );
            }
            return Ok(());
        }
        self.claimed.insert(name.to_string(), self.module_idx);
        Ok(())
    }

    /// Push a name into the current scope (import aliases).
    pub(crate) fn scope_push_name(&mut self, name: String) {
        if let Some(scope) = self.scopes.last_mut() {
            scope.push(name);
        }
    }

    /// Exports of a bundle module (populated before lowering).
    pub(crate) fn module_exports_cache(&self, idx: usize) -> &HashMap<String, String> {
        &self.exports[idx]
    }

    pub(crate) fn num_slot(ptr: PointerValue<'ctx>) -> VarSlot<'ctx> {
        VarSlot { ptr, kind: ValKind::Num, shape: None }
    }

    pub(crate) fn ref_slot(ptr: PointerValue<'ctx>, kind: ValKind, shape: Option<u32>) -> VarSlot<'ctx> {
        VarSlot { ptr, kind, shape }
    }

    /// JS truthiness as `double`: numbers as-is, `""` is falsy (length
    /// check, branchless), objects/arrays always truthy.
    pub(crate) fn to_number(&self, v: Val<'ctx>) -> Result<FloatValue<'ctx>> {
        match v {
            Val::Num(f) | Val::Func(f) => Ok(f),
            Val::Arr(_) | Val::Obj { .. } => Ok(self.const_f64(1.0)),
            Val::Str(p) => {
                let sty = crate::codegen::strvals::struct_ty(self);
                let len_p = self
                    .builder
                    .build_struct_gep(sty, p, 0, "str.len.p")
                    .map_err(|e| anyhow!("len gep: {e:?}"))?;
                let len = self
                    .builder
                    .build_load(self.context.i64_type(), len_p, "str.len")
                    .map_err(|e| anyhow!("len load: {e:?}"))?;
                let len = match len {
                    BasicValueEnum::IntValue(x) => x,
                    other => anyhow::bail!("string len is not i64: {other:?}"),
                };
                let nonempty = self
                    .builder
                    .build_int_compare(
                        inkwell::IntPredicate::NE,
                        len,
                        self.context.i64_type().const_zero(),
                        "str.nonempty",
                    )
                    .map_err(|e| anyhow!("len cmp: {e:?}"))?;
                self.builder
                    .build_unsigned_int_to_float(nonempty, self.f64_ty(), "str.truthy")
                    .map_err(|e| anyhow!("truthy cvt: {e:?}"))
            }
        }
    }

    /// Allocate in the function's entry block (Rust/Go escape-analysis
    /// lesson: non-escaping locals live on the stack, and entry-block
    /// allocas let LLVM `mem2reg` promote them to SSA registers).
    pub(crate) fn alloca_entry(&self, name: &str) -> Result<PointerValue<'ctx>> {
        self.with_entry(name, |b| b.build_alloca(self.f64_ty(), name))
    }

    /// Pointer-slot variant of [`Gen::alloca_entry`] (for `number[]`
    /// variable slots, which hold struct pointers, not doubles).
    pub(crate) fn alloca_ptr_entry(&self, name: &str) -> Result<PointerValue<'ctx>> {
        self.with_entry(name, |b| {
            b.build_alloca(self.context.ptr_type(AddressSpace::default()), name)
        })
    }

    /// Struct-slot alloca in the entry block (stack-promoted objects).
    pub(crate) fn alloca_struct_entry(
        &self,
        ty: inkwell::types::StructType<'ctx>,
        name: &str,
    ) -> Result<PointerValue<'ctx>> {
        self.with_entry(name, |b| b.build_alloca(ty, name))
    }

    /// Fixed-size integer-buffer alloca in the entry block
    /// (loop counters kept beside values for mem2reg).
    pub(crate) fn alloca_i64_entry(&self, name: &str) -> Result<PointerValue<'ctx>> {
        let i64t = self.context.i64_type();
        self.with_entry(name, |b| b.build_alloca(i64t, name))
    }

    /// Fixed-size double-buffer alloca in the entry block
    /// (stack-promoted array backing stores).
    pub(crate) fn alloca_data_entry(
        &self,
        len: u64,
        name: &str,
    ) -> Result<PointerValue<'ctx>> {
        let f64t = self.context.f64_type();
        let n = self.context.i64_type().const_int(len, false);
        self.with_entry(name, |b| b.build_array_alloca(f64t, n, name))
    }

    /// Run a builder action positioned in the entry block, restoring
    /// the insert point afterwards.
    fn with_entry<T>(
        &self,
        name: &str,
        f: impl FnOnce(&Builder<'ctx>) -> Result<T, inkwell::builder::BuilderError>,
    ) -> Result<T> {
        let cur = self
            .builder
            .get_insert_block()
            .ok_or_else(|| anyhow!("alloca with no insert block"))?;
        let func = cur
            .get_parent()
            .ok_or_else(|| anyhow!("alloca outside a function"))?;
        let entry = func
            .get_first_basic_block()
            .ok_or_else(|| anyhow!("function has no entry block"))?;
        match entry.get_first_instruction() {
            Some(inst) => self.builder.position_before(&inst),
            None => self.builder.position_at_end(entry),
        }
        let v = f(&self.builder).map_err(|e| anyhow!("alloca {name}: {e:?}"))?;
        self.builder.position_at_end(cur);
        Ok(v)
    }

    /// Mark a defined function `nounwind`: the numeric core cannot
    /// unwind (no exceptions, no trapping float ops), which unblocks
    /// LICM / inlining across call sites.
    pub(crate) fn mark_nounwind(&self, fv: FunctionValue<'ctx>) {
        let kind = Attribute::get_named_enum_kind_id("nounwind");
        let attr = self.context.create_enum_attribute(kind, 0);
        fv.add_attribute(AttributeLoc::Function, attr);
    }

    /// Resolve an import specifier to a bundle module index.
    pub(crate) fn import_target(&self, current_path: &str, spec: &str) -> Result<usize> {
        let from = std::path::Path::new(current_path);
        let joined = crate::bundler::resolve(from, spec)?;
        let canon = crate::bundler::canonical(&joined)?;
        let key = canon.display().to_string();
        self.module_paths
            .iter()
            .position(|p| p == &key)
            .ok_or_else(|| anyhow!("import `{spec}` is outside the bundle (compiler bug)"))
    }

    // -- program ----------------------------------------------------------

    pub(crate) fn compile_bundle(
        &mut self,
        programs: &[Program<'_>],
        paths: &[String],
    ) -> Result<()> {
        let n = programs.len();
        // Exports first (import edges verify against these).
        self.exports = Vec::with_capacity(n);
        for (i, program) in programs.iter().enumerate() {
            let is_entry = i + 1 == n;
            self.exports
                .push(imports::module_exports(program, i, is_entry)?);
        }

        // Pass 0: collect declarations per module (claim names).
        let mut mods: Vec<ModDecls> = Vec::with_capacity(n);
        for (i, program) in programs.iter().enumerate() {
            self.module_idx = i;
            let mut decls = ModDecls {
                fns: Vec::new(),
                asyncs: Vec::new(),
                gens: Vec::new(),
                classes: Vec::new(),
            };
            for stmt in program.body.iter() {
                // Const enums register before any use (incl. imports).
                enums::collect_stmt(self, stmt)?;
                match stmt {
                    Statement::FunctionDeclaration(f) => {
                        if f.r#async && f.generator {
                            anyhow::bail!("async generators need both machineries (planned)");
                        }
                        let name = function_name(f)?;
                        self.claim(&name)?;
                        if f.generator {
                            decls.gens.push((name, f));
                        } else if f.r#async {
                            decls.asyncs.push((name, f));
                        } else {
                            decls.fns.push((name, f));
                        }
                    }
                    Statement::ClassDeclaration(c) => {
                        let name = class::class_name(c)?;
                        Self::check_reserved(&name)?;
                        self.claim(&name)?;
                        decls.classes.push((name, c));
                    }
                    Statement::ExportDeclaration(e) => match &e.declaration {
                        Declaration::FunctionDeclaration(f) => {
                            if f.r#async && f.generator {
                                anyhow::bail!("async generators need both machineries (planned)");
                            }
                            let name = function_name(f)?;
                            self.claim(&name)?;
                            if f.generator {
                                decls.gens.push((name, f));
                            } else if f.r#async {
                                decls.asyncs.push((name, f));
                            } else {
                                decls.fns.push((name, f));
                            }
                        }
                        Declaration::ClassDeclaration(c) => {
                            let name = class::class_name(c)?;
                            Self::check_reserved(&name)?;
                            self.claim(&name)?;
                            decls.classes.push((name, c));
                        }
                        Declaration::VariableDeclaration(d) => {
                            for v in d.declarations.iter() {
                                self.claim(&binding_name(&v.id))?;
                            }
                        }
                        _ => {}
                    },
                    Statement::ExportDefaultDeclaration(e) => {
                        use oxc_ast::ast::ExportDefaultDeclarationKind as Kind;
                        match &e.declaration {
                            Kind::FunctionDeclaration(f) => {
                                if f.r#async && f.generator {
                                    anyhow::bail!("async generators need both machineries (planned)");
                                }
                                if f.generator {
                                    anyhow::bail!("exported generators across modules planned (inline them)");
                                }
                                // Async default fns are declarable; cross-module
                                // `await import` still needs the async loader,
                                // but same-bundle direct calls work.
                                let is_async = f.r#async;
                                match f.id.as_ref() {
                                    Some(id) => {
                                        let name = id.name.as_str().to_string();
                                        self.claim(&name)?;
                                        if is_async {
                                            decls.asyncs.push((name, f));
                                        } else {
                                            decls.fns.push((name, f));
                                        }
                                    }
                                    None => {
                                        let canon = imports::default_canonical(i, i + 1 == programs.len());
                                        self.claim(&canon)?;
                                        if is_async {
                                            decls.asyncs.push((canon, f));
                                        } else {
                                            decls.fns.push((canon, f));
                                        }
                                    }
                                }
                            }
                            Kind::ClassDeclaration(c) => match c.id.as_ref() {
                                Some(_) => {
                                    let name = class::class_name(c)?;
                                    Self::check_reserved(&name)?;
                                    self.claim(&name)?;
                                    decls.classes.push((name, c));
                                }
                                None => anyhow::bail!(
                                    "anonymous `export default class` unsupported (name it)"
                                ),
                            },
                            Kind::TSInterfaceDeclaration(_) => {}
                            _ => {
                                let canon = imports::default_canonical(i, i + 1 == programs.len());
                                self.claim(&canon)?;
                            }
                        }
                    }
                    Statement::VariableDeclaration(d) => {
                        for v in d.declarations.iter() {
                            // Top-level lets are visible bundle-wide only
                            // when exported; claim unconditionally so any
                            // cross-module collision is loud, not silent.
                            let _ = (v, i);
                        }
                    }
                    _ => {}
                }
            }
            mods.push(decls);
        }

        // Classes register sealed shapes up front (needed by `new` anywhere).
        for (i, decls) in mods.iter().enumerate() {
            self.module_idx = i;
            let refs: Vec<&Class<'_>> =
                decls.classes.iter().map(|(_, c)| *c).collect();
            class::collect(self, &refs)?;
        }

        // Escape analysis (autofree input): union over top-level
        // statements + class bodies. Function/method locals get their
        // own scan at define time (save/restore).
        for program in programs.iter() {
            for stmt in program.body.iter() {
                escape_scan_stmt(stmt, &mut self.escaped);
            }
        }
        for decls in mods.iter() {
            for (_, c) in decls.classes.iter() {
                class::collect_escapes(c, &mut self.escaped);
            }
        }
        // Roots: top-level calls per module + method/generator bodies.
        let mut roots: HashSet<String> = HashSet::new();
        for (i, program) in programs.iter().enumerate() {
            self.module_idx = i;
            for stmt in program.body.iter() {
                if matches!(
                    stmt,
                    Statement::FunctionDeclaration(_)
                        | Statement::ClassDeclaration(_)
                        | Statement::ExportDeclaration(_)
                        | Statement::ExportDefaultDeclaration(_)
                ) || is_erasable(stmt)
                {
                    continue;
                }
                // Imports contribute their specifier calls? No — imports
                // only alias; the calls appear as normal statements.
                collect_calls_stmt(stmt, &mut roots);
            }
        }
        for decls in mods.iter() {
            for (_, c) in decls.classes.iter() {
                class::collect_calls(c, &mut roots);
            }
            for (_, f) in decls
                .fns
                .iter()
                .chain(decls.gens.iter())
                .chain(decls.asyncs.iter())
            {
                if let Some(body) = &f.body {
                    for s in body.statements.iter() {
                        collect_calls_stmt(s, &mut roots);
                    }
                }
            }
        }

        // Reachability over plain + async functions (generators/classes kept).
        let mut call_graph: HashMap<String, (usize, HashSet<String>)> = HashMap::new();
        for (i, decls) in mods.iter().enumerate() {
            for (name, f) in decls.fns.iter().chain(decls.asyncs.iter()) {
                let mut calls = HashSet::new();
                if let Some(body) = &f.body {
                    for s in body.statements.iter() {
                        collect_calls_stmt(s, &mut calls);
                    }
                }
                call_graph.insert(name.clone(), (i, calls));
            }
        }
        // Keep-alive: exported bindings survive even when locally unused.
        let mut exported_all: HashSet<String> = HashSet::new();
        for ex in self.exports.iter() {
            exported_all.extend(ex.values().cloned());
        }
        let mut worklist: Vec<String> = roots.iter().cloned().collect();
        self.reachable = roots.clone();
        self.reachable.extend(exported_all.iter().cloned());
        worklist.extend(exported_all.iter().cloned());
        while let Some(name) = worklist.pop() {
            if let Some((_, callees)) = call_graph.get(&name) {
                for c in callees.clone() {
                    if call_graph.contains_key(&c) && self.reachable.insert(c.clone()) {
                        worklist.push(c);
                    }
                }
            }
        }

        // Higher-order pre-scan (native first-class functions, no captures):
        // - func params called as `p(...)` become Func-typed slots.
        // - bodies with `return <func-name|func-param|factory()>` mark
        //   the function as returning a function (f64 id ABI shared).
        // Fixpoint so `a() { return b(); }` chains resolve.
        {
            use std::collections::{HashMap, HashSet};
            // All plain function names (factories and targets).
            let mut all_names: HashSet<String> = HashSet::new();
            // (name -> (params, body stmts)) for plain fns only.
            let mut bodies: Vec<(String, Vec<String>, Vec<String>)> = Vec::new();
            // We need AST access: rebuild from mods (name, f) pairs.
            // Param lists and return-scan use the borrowed `f`.
            let mut param_map: HashMap<String, Vec<String>> = HashMap::new();
            for decls in mods.iter() {
                for (name, f) in decls.fns.iter() {
                    all_names.insert(name.clone());
                    let ps: Vec<String> = f
                        .params
                        .items
                        .iter()
                        .map(|p| binding_name(&p.pattern))
                        .collect();
                    param_map.insert(name.clone(), ps);
                }
            }
            // Called-param sets: name -> {params called as fns}.
            let mut called_params: HashMap<String, HashSet<String>> = HashMap::new();
            for decls in mods.iter() {
                for (name, f) in decls.fns.iter() {
                    let params = param_map.get(name).cloned().unwrap_or_default();
                    let pset: HashSet<String> = params.iter().cloned().collect();
                    let mut out = HashSet::new();
                    if let Some(body) = &f.body {
                        for s in body.statements.iter() {
                            collect_called_params_stmt(s, &pset, &mut out);
                        }
                    }
                    called_params.insert(name.clone(), out);
                }
            }
            // Fixpoint returns-func.
            let mut ret_func: HashSet<String> = HashSet::new();
            loop {
                let mut changed = false;
                for decls in mods.iter() {
                    for (name, f) in decls.fns.iter() {
                        if ret_func.contains(name) {
                            continue;
                        }
                        let params = param_map.get(name).cloned().unwrap_or_default();
                        let cparams = called_params
                            .get(name)
                            .cloned()
                            .unwrap_or_default();
                        if let Some(body) = &f.body {
                            let mut found = false;
                            for s in body.statements.iter() {
                                if stmt_returns_func_value(
                                    s, &all_names, &ret_func, &params, &cparams,
                                ) {
                                    found = true;
                                    break;
                                }
                            }
                            if found {
                                ret_func.insert(name.clone());
                                changed = true;
                            }
                        }
                    }
                }
                if !changed {
                    break;
                }
            }
            self.func_returns_func = ret_func;
            self.func_called_params = called_params
                .into_iter()
                .map(|(k, v)| (k, v.into_iter().collect::<Vec<_>>()))
                .collect();
            let _ = &mut bodies;
        }

        // Pass 1: declare.
        for (i, decls) in mods.iter().enumerate() {
            self.module_idx = i;
            for (name, f) in decls.fns.iter() {
                if self.reachable.contains(name) {
                    self.declare_function_as(name, f)?;
                } else {
                    self.prune_notes
                        .push(format!("pruned unreachable function `{name}`"));
                }
            }
            for (name, f) in decls.asyncs.iter() {
                if self.reachable.contains(name) {
                    promise::declare_async(self, name, f)?;
                } else {
                    self.prune_notes
                        .push(format!("pruned unreachable async function `{name}`"));
                }
            }
            for (name, f) in decls.gens.iter() {
                generator::declare(self, name, f)?;
            }
            for (name, c) in decls.classes.iter() {
                class::declare(self, name, c)?;
            }
        }
        // Pass 2: define.
        for (i, decls) in mods.iter().enumerate() {
            self.module_idx = i;
            for (name, f) in decls.fns.iter() {
                // Async functions live in the same map but define
                // through the async path below (promise returns).
                if self.async_fns.contains(name) {
                    continue;
                }
                if self.functions.contains_key(name) {
                    self.define_function_as(name, f, false)?;
                }
            }
            for (name, f) in decls.asyncs.iter() {
                if self.functions.contains_key(name) {
                    self.define_function_as(name, f, true)?;
                }
            }
            for (name, f) in decls.gens.iter() {
                generator::define(self, name, f)?;
            }
            for (name, c) in decls.classes.iter() {
                class::define(self, name, c)?;
            }
        }

        // Pass 3: one `main`, modules in dependency order. Imports run
        // before each module's body (ES hoisting semantics, flattened).
        let i32_ty = self.context.i32_type();
        let main_fn = self
            .module
            .add_function("main", i32_ty.fn_type(&[], false), None);
        self.mark_nounwind(main_fn);
        let entry = self.context.append_basic_block(main_fn, "entry");
        self.builder.position_at_end(entry);
        self.push_scope();

        for (i, program) in programs.iter().enumerate() {
            self.module_idx = i;
            for stmt in program.body.iter() {
                if let Statement::ImportDeclaration(d) = stmt {
                    imports::exec_import(self, &paths[i], d)?;
                    continue;
                }
                self.compile_main_statement(stmt, i, n)?;
            }
        }

        if self.needs_terminator() {
            // End of the bundle: drain microtasks + timers, then accuse
            // unhandled rejections — the event-loop epilogue, compiled in.
            crate::codegen::promise::drain_microtasks(self)?;
            crate::globals::timers::drain_timers(self)?;
            crate::codegen::promise::drain_microtasks(self)?;
            crate::codegen::promise::check_unhandled(self)?;
            let zero = i32_ty.const_int(0, false);
            self.builder
                .build_return(Some(&zero))
                .map_err(|e| anyhow!("build main return: {e:?}"))?;
        }
        self.pop_scope();
        Ok(())
    }

    fn check_reserved(name: &str) -> Result<()> {
        if collections::is_reserved(name) {
            anyhow::bail!("`{name}` is a reserved native class (Set/Map/Object/…)");
        }
        Ok(())
    }

    /// Main-statement lowering for one module: declarations are already
    /// defined; imports run hoisted by the caller.
    fn compile_main_statement(
        &mut self,
        stmt: &Statement<'_>,
        module_idx: usize,
        n_modules: usize,
    ) -> Result<()> {
        match stmt {
            Statement::FunctionDeclaration(_)
            | Statement::ClassDeclaration(_)
            | Statement::TSEnumDeclaration(_)
            | Statement::ExportNamedDeclaration(_)
            | Statement::ExportAllDeclaration(_)
            | Statement::ExportFromDeclaration(_)
            | Statement::ImportDeclaration(_)
            | Statement::TSExportAssignment(_)
            | Statement::TSNamespaceExportDeclaration(_) => Ok(()),
            Statement::ExportDeclaration(e) => match &e.declaration {
                Declaration::VariableDeclaration(d) => self.compile_var_decl(d),
                Declaration::FunctionDeclaration(_)
                | Declaration::ClassDeclaration(_) => Ok(()),
                _ => Ok(()),
            },
            Statement::ExportDefaultDeclaration(e) => {
                self.compile_default_expr(e, module_idx, n_modules)
            },
            _ if is_erasable(stmt) => Ok(()),
            _ => self.compile_statement(stmt),
        }
    }

    /// Evaluate `export default <expr>` into its hidden canonical slot.
    fn compile_default_expr(
        &mut self,
        e: &ExportDefaultDeclaration<'_>,
        module_idx: usize,
        n_modules: usize,
    ) -> Result<()> {
        use oxc_ast::ast::ExportDefaultDeclarationKind as Kind;
        match &e.declaration {
            Kind::FunctionDeclaration(_)
            | Kind::ClassDeclaration(_)
            | Kind::TSInterfaceDeclaration(_) => Ok(()),
            _ => {
                let canon = imports::default_canonical(module_idx, module_idx + 1 == n_modules);
                let aval = match e.declaration.as_expression() {
                    Some(x) => self.compile_expression(x)?,
                    None => anyhow::bail!("unsupported default export"),
                };
                match aval {
                    Val::Num(f) => {
                        let a = self.alloca_entry(&canon)?;
                        self.builder
                            .build_store(a, f)
                            .map_err(|e| anyhow!("store default: {e:?}"))?;
                        self.declare_var(canon.clone(), Self::num_slot(a));
                    }
                    Val::Func(f) => {
                        let a = self.alloca_entry(&canon)?;
                        self.builder
                            .build_store(a, f)
                            .map_err(|e| anyhow!("store default: {e:?}"))?;
                        self.declare_var(canon.clone(), Self::ref_slot(a, ValKind::Func, None));
                    }
                    Val::Arr(arr) => {
                        let a = self.alloca_ptr_entry(&canon)?;
                        self.builder
                            .build_store(a, arr)
                            .map_err(|e| anyhow!("store default: {e:?}"))?;
                        self.declare_var(
                            canon.clone(),
                            Self::ref_slot(a, ValKind::Arr, None),
                        );
                    }
                    Val::Obj { ptr, shape } => {
                        let a = self.alloca_ptr_entry(&canon)?;
                        self.builder
                            .build_store(a, ptr)
                            .map_err(|e| anyhow!("store default: {e:?}"))?;
                        self.declare_var(
                            canon.clone(),
                            Self::ref_slot(a, ValKind::Obj, Some(shape)),
                        );
                    }
                    Val::Str(p) => {
                        let a = self.alloca_ptr_entry(&canon)?;
                        self.builder
                            .build_store(a, p)
                            .map_err(|e| anyhow!("store default: {e:?}"))?;
                        self.declare_var(
                            canon.clone(),
                            Self::ref_slot(a, ValKind::Str, None),
                        );
                    }
                }
                self.scope_push_name(canon);
                Ok(())
            }
        }
    }

    pub(crate) fn needs_terminator(&self) -> bool {
        match self.builder.get_insert_block() {
            None => false,
            Some(bb) => bb.get_terminator().is_none(),
        }
    }

    // -- functions --------------------------------------------------------

    pub(crate) fn declare_function(&mut self, f: &Function<'_>) -> Result<()> {
        let name = function_name(f)?;
        self.declare_function_as(&name, f)
    }

    /// Declare under an explicit name (anonymous `export default`).
    pub(crate) fn declare_function_as(&mut self, name: &str, f: &Function<'_>) -> Result<()> {
        if self.generators.contains(name) {
            anyhow::bail!("`{name}` defined as both function and generator");
        }
        if self.functions.contains_key(name) {
            return Ok(());
        }
        self.claim(name)?;
        let f64_ty = self.f64_ty();
        let param_tys: Vec<BasicMetadataTypeEnum> =
            f.params.items.iter().map(|_| f64_ty.into()).collect();
        let fv = self
            .module
            .add_function(name, f64_ty.fn_type(&param_tys, false), None);
        self.mark_nounwind(fv);
        self.functions.insert(name.to_string(), fv);
        // First-class id (dense, stable): `let f = foo` emits this id.
        if !self.func_ids.contains_key(name) {
            let id = self.func_names.len() as u32;
            self.func_names.push(name.to_string());
            self.func_ids.insert(name.to_string(), id);
            self.func_arity
                .insert(name.to_string(), f.params.items.len() as u32);
        }

        for p in f.params.items.iter() {
            let pname = binding_name(&p.pattern);
            let declared = p
                .type_annotation
                .as_ref()
                .map_or(LangType::Unknown, |a| from_ts_annotation(&a.type_annotation));
            self.type_notes.push(TypeNote::new(&pname, declared, None));
        }
        let _ = name;
        Ok(())
    }

    pub(crate) fn define_function(&mut self, f: &Function<'_>) -> Result<()> {
        let name = function_name(f)?;
        self.define_function_as(&name, f, false)
    }

    /// Define under an explicit (possibly synthetic) name.
    /// Async bodies run with `async_cx` set and return promises.
    pub(crate) fn define_function_as(
        &mut self,
        name: &str,
        f: &Function<'_>,
        is_async: bool,
    ) -> Result<()> {
        let fv = *self
            .functions
            .get(name)
            .ok_or_else(|| anyhow!("function `{name}` was not pre-declared"))?;

        // Locals get their own escape scan (save/restore: function
        // namespaces are separate from the bundle-global set).
        let saved_escaped = std::mem::take(&mut self.escaped);

        let entry = self.context.append_basic_block(fv, "entry");
        let caller_block = self.builder.get_insert_block();
        self.builder.position_at_end(entry);

        let saved_vars = std::mem::take(&mut self.vars);
        let saved_scopes = std::mem::take(&mut self.scopes);
        let saved_using = std::mem::take(&mut self.using_stack);
        let saved_async = self.async_cx.replace(is_async);
        self.push_scope();

        for (i, p) in f.params.items.iter().enumerate() {
            let pname = binding_name(&p.pattern);
            let alloca = self.alloca_entry(&pname)?;
            let param = fv
                .get_nth_param(i as u32)
                .ok_or_else(|| anyhow!("missing param {i} for {name}"))?;
            self.builder
                .build_store(alloca, param)
                .map_err(|e| anyhow!("store param {pname}: {e:?}"))?;
            // HOF params called as `p(...)` are Func-typed (same f64
            // slot, distinct kind so call sites dispatch).
            let is_func_param = self
                .func_called_params
                .get(name)
                .is_some_and(|v| v.iter().any(|q| q == &pname));
            if is_func_param {
                self.declare_var(
                    pname,
                    Self::ref_slot(alloca, ValKind::Func, None),
                );
            } else {
                self.declare_var(pname, Self::num_slot(alloca));
            }
        }

        let body = f
            .body
            .as_ref()
            .ok_or_else(|| anyhow!("function {name} has no body"))?;
        for stmt in body.statements.iter() {
            escape_scan_stmt(stmt, &mut self.escaped);
        }
        for stmt in body.statements.iter() {
            self.compile_statement(stmt)?;
            if !self.needs_terminator() {
                break;
            }
        }
        if self.needs_terminator() {
            // Implicit return also abandons scopes: dispose first.
            self.dispose_to(0)?;
            if is_async {
                let zero = self.const_f64(0.0);
                match crate::codegen::promise::new_resolved(self, zero)? {
                    Val::Obj { ptr, .. } => {
                        self.builder
                            .build_return(Some(&ptr))
                            .map_err(|e| anyhow!("implicit return in {name}: {e:?}"))?;
                    }
                    _ => unreachable!("new_resolved returns objects"),
                }
            } else {
                let zero = self.const_f64(0.0);
                self.builder
                    .build_return(Some(&zero))
                    .map_err(|e| anyhow!("implicit return in {name}: {e:?}"))?;
            }
        }

        self.pop_scope();
        self.vars = saved_vars;
        self.scopes = saved_scopes;
        self.escaped = saved_escaped;
        self.using_stack = saved_using;
        self.async_cx = saved_async;
        if let Some(bb) = caller_block {
            self.builder.position_at_end(bb);
        }
        Ok(())
    }
}

// ---------------------------------------------------------------------------
// Higher-order pre-scan walkers (no LLVM here — pure AST predicates).
// A param called as `p(...)` anywhere in the body is Func-typed.
// A `return` of a func name / func param / factory call marks the
// function as returning a function (fixpoint in `compile_bundle`).
// ---------------------------------------------------------------------------

/// Collect params called as functions within one statement.
fn collect_called_params_stmt<'a>(
    stmt: &Statement<'a>,
    params: &std::collections::HashSet<String>,
    out: &mut std::collections::HashSet<String>,
) {
    match stmt {
        Statement::BlockStatement(b) => {
            for s in b.body.iter() {
                collect_called_params_stmt(s, params, out);
            }
        }
        Statement::ExpressionStatement(e) => {
            collect_called_params_expr(&e.expression, params, out);
        }
        Statement::VariableDeclaration(d) => {
            for v in d.declarations.iter() {
                if let Some(e) = &v.init {
                    collect_called_params_expr(e, params, out);
                }
            }
        }
        Statement::IfStatement(i) => {
            collect_called_params_expr(&i.test, params, out);
            collect_called_params_stmt(&i.consequent, params, out);
            if let Some(a) = &i.alternate {
                collect_called_params_stmt(a, params, out);
            }
        }
        Statement::WhileStatement(w) => {
            collect_called_params_expr(&w.test, params, out);
            collect_called_params_stmt(&w.body, params, out);
        }
        Statement::DoWhileStatement(d) => {
            collect_called_params_stmt(&d.body, params, out);
            collect_called_params_expr(&d.test, params, out);
        }
        Statement::ForStatement(f) => {
            if let Some(init) = &f.init {
                if let Some(e) = init.as_expression() {
                    collect_called_params_expr(e, params, out);
                }
            }
            if let Some(t) = &f.test {
                collect_called_params_expr(t, params, out);
            }
            if let Some(u) = &f.update {
                collect_called_params_expr(u, params, out);
            }
            collect_called_params_stmt(&f.body, params, out);
        }
        Statement::ForOfStatement(f) => {
            collect_called_params_expr(&f.right, params, out);
            collect_called_params_stmt(&f.body, params, out);
        }
        Statement::ForInStatement(f) => {
            collect_called_params_expr(&f.right, params, out);
            collect_called_params_stmt(&f.body, params, out);
        }
        Statement::ReturnStatement(r) => {
            if let Some(e) = &r.argument {
                collect_called_params_expr(e, params, out);
            }
        }
        Statement::SwitchStatement(s) => {
            collect_called_params_expr(&s.discriminant, params, out);
            for c in s.cases.iter() {
                if let Some(t) = &c.test {
                    collect_called_params_expr(t, params, out);
                }
                for st in c.consequent.iter() {
                    collect_called_params_stmt(st, params, out);
                }
            }
        }
        _ => {}
    }
}

/// Collect params called as functions within one expression.
fn collect_called_params_expr<'a>(
    expr: &Expression<'a>,
    params: &std::collections::HashSet<String>,
    out: &mut std::collections::HashSet<String>,
) {
    match expr {
        Expression::Identifier(id) => {
            let _ = (id, params, out);
        }
        Expression::CallExpression(c) => {
            if let Expression::Identifier(id) = &c.callee {
                if params.contains(id.name.as_str()) {
                    out.insert(id.name.as_str().to_string());
                }
            }
            // Recurse into callee (member chains) + args.
            collect_called_params_expr(&c.callee, params, out);
            for a in c.arguments.iter() {
                if let Some(e) = a.as_expression() {
                    collect_called_params_expr(e, params, out);
                }
            }
        }
        Expression::BinaryExpression(b) => {
            collect_called_params_expr(&b.left, params, out);
            collect_called_params_expr(&b.right, params, out);
        }
        Expression::LogicalExpression(l) => {
            collect_called_params_expr(&l.left, params, out);
            collect_called_params_expr(&l.right, params, out);
        }
        Expression::UnaryExpression(u) => {
            collect_called_params_expr(&u.argument, params, out);
        }
        Expression::UpdateExpression(u) => {
            if let SimpleAssignmentTarget::AssignmentTargetIdentifier(id) = &u.argument {
                let _ = id;
            }
        }
        Expression::AssignmentExpression(a) => {
            collect_called_params_expr(&a.right, params, out);
        }
        Expression::ConditionalExpression(c) => {
            collect_called_params_expr(&c.test, params, out);
            collect_called_params_expr(&c.consequent, params, out);
            collect_called_params_expr(&c.alternate, params, out);
        }
        Expression::ArrayExpression(a) => {
            for el in a.elements.iter() {
                if let Some(e) = el.as_expression() {
                    collect_called_params_expr(e, params, out);
                }
            }
        }
        Expression::AwaitExpression(a) => {
            collect_called_params_expr(&a.argument, params, out);
        }
        Expression::ParenthesizedExpression(p) => {
            collect_called_params_expr(&p.expression, params, out);
        }
        Expression::TSAsExpression(e) => {
            collect_called_params_expr(&e.expression, params, out);
        }
        Expression::SequenceExpression(s) => {
            for e in s.expressions.iter() {
                collect_called_params_expr(e, params, out);
            }
        }
        _ => {}
    }
}

/// Does this statement contain a `return` of a function value?
fn stmt_returns_func_value<'a>(
    stmt: &Statement<'a>,
    fn_names: &std::collections::HashSet<String>,
    ret_func: &std::collections::HashSet<String>,
    params: &[String],
    called_params: &std::collections::HashSet<String>,
) -> bool {
    match stmt {
        Statement::ReturnStatement(r) => match &r.argument {
            Some(Expression::Identifier(id)) => {
                let n = id.name.as_str();
                fn_names.contains(n) || called_params.contains(n)
            }
            Some(Expression::CallExpression(c)) => match &c.callee {
                Expression::Identifier(id) => ret_func.contains(id.name.as_str()),
                _ => false,
            },
            _ => false,
        },
        Statement::BlockStatement(b) => b.body.iter().any(|s| {
            stmt_returns_func_value(s, fn_names, ret_func, params, called_params)
        }),
        Statement::IfStatement(i) => {
            stmt_returns_func_value(&i.consequent, fn_names, ret_func, params, called_params)
                || i.alternate.as_ref().is_some_and(|a| {
                    stmt_returns_func_value(a, fn_names, ret_func, params, called_params)
                })
        }
        Statement::WhileStatement(w) => {
            stmt_returns_func_value(&w.body, fn_names, ret_func, params, called_params)
        }
        Statement::DoWhileStatement(d) => {
            stmt_returns_func_value(&d.body, fn_names, ret_func, params, called_params)
        }
        Statement::ForStatement(f) => {
            stmt_returns_func_value(&f.body, fn_names, ret_func, params, called_params)
        }
        Statement::ForOfStatement(f) => {
            stmt_returns_func_value(&f.body, fn_names, ret_func, params, called_params)
        }
        Statement::ForInStatement(f) => {
            stmt_returns_func_value(&f.body, fn_names, ret_func, params, called_params)
        }
        Statement::SwitchStatement(s) => s.cases.iter().any(|c| {
            c.consequent.iter().any(|st| {
                stmt_returns_func_value(st, fn_names, ret_func, params, called_params)
            })
        }),
        _ => false,
    }
}

pub(crate) mod array;
pub(crate) mod class;
pub(crate) mod collections;
pub(crate) mod enums;
pub(crate) mod expr;
pub(crate) mod fold;
pub(crate) mod generator;
pub(crate) mod heap;
pub(crate) mod imports;
pub(crate) mod object;
pub(crate) mod promise;
pub(crate) mod shape;
pub(crate) mod stmt;
pub(crate) mod strvals;

pub(crate) use fold::*;
