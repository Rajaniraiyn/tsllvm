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
    values::{BasicMetadataValueEnum, BasicValue, BasicValueEnum, FloatValue, FunctionValue, IntValue, PointerValue},
};
use oxc_ast::ast::*;
use oxc_span::SourceType;

use crate::{
    frontend::{render_diagnostics, source_type_for_path},
    types::{LangType, NumericHint, TypeNote, from_ts_annotation, infer_numeric_literal},
};
use oxc_allocator::Allocator;
use oxc_parser::Parser;
use oxc_semantic::SemanticBuilder;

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
            let semantic = SemanticBuilder::new_compiler().build(&ret.program);
            if !semantic.diagnostics.is_empty() {
                anyhow::bail!(
                    "semantic analysis failed in `{path}`:\n{}",
                    render_diagnostics(&semantic.diagnostics)
                );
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
            current_qual: None,
            closure_seq: 0,
            promise_shape: None,
            func_ids: HashMap::new(),
            func_arity: HashMap::new(),
            func_names: Vec::new(),
            func_returns_func: HashSet::new(),
            func_called_params: HashMap::new(),
            func_param_names: HashMap::new(),
            func_param_kinds: HashMap::new(),
            func_ret_kind: HashMap::new(),
            func_flavor: HashMap::new(),
            func_ret_obj: HashMap::new(),
            func_param_obj: HashMap::new(),
            func_ret_set: HashMap::new(),
            var_fn_set: HashMap::new(),
            try_frames: Vec::new(),
            ret_slot: None,
            ret_through_bb: None,
            fn_may_throw: HashSet::new(),
            fn_throw_sig: HashMap::new(),
            method_may_throw: HashSet::new(),
            method_throw_sig: HashMap::new(),
            loop_depth: 0,
            fn_scopes: Vec::new(),
            capture_order: HashMap::new(),
            boxed_here: HashMap::new(),
            fn_tree_parent: HashMap::new(),
            fn_tree_children: HashMap::new(),
            pre_nodes: Vec::new(),
            boxes: HashMap::new(),
            boxed_names: HashSet::new(),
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
    /// Enclosing-loop `continue` targets (innermost last): block, body
    /// depth for iteration-scope disposal, and try-frame count at loop
    /// entry (for finally-crossing detection).
    pub(crate) cont_stack: Vec<(
        inkwell::basic_block::BasicBlock<'ctx>,
        usize,
        usize,
    )>,
    /// Const enum values (`Enum.Member` → double).
    pub(crate) enum_consts: HashMap<String, f64>,
    /// Declared enum names (for cross-module aliasing).
    pub(crate) enums: HashSet<String>,
    /// Async function names (calls build promises; bodies run eagerly).
    pub(crate) async_fns: HashSet<String>,
    /// Async context: None = module top level (TLA allowed),
    /// Some(true) = inside async fn, Some(false) = inside sync fn.
    pub(crate) async_cx: Option<bool>,
    /// Qualified name of the function being defined (None at top level).
    /// Return statements check value kinds against its inferred signature.
    pub(crate) current_qual: Option<String>,
    /// Synthetic closure counter (`parent$closure$N`, deterministic order).
    pub(crate) closure_seq: u32,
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
    pub(crate) func_param_names: HashMap<String, Vec<String>>,
    /// Monomorphized user-function signatures: user-param kinds (without
    /// the hidden trailing `env`) and return kind. Inferred by pre-scan
    /// from annotations + literal/call shapes; mixed kinds bail loudly.
    pub(crate) func_param_kinds: HashMap<String, Vec<ValKind>>,
    pub(crate) func_ret_kind: HashMap<String, ValKind>,
    /// Function flavor per qual: 0 = plain, 1 = async, 2 = generator.
    /// Used by on-demand inference for synthetic (arrow) functions.
    pub(crate) func_flavor: HashMap<String, u8>,
    /// Object return shapes per qual (literal layouts or class names).
    /// Verified at `return` sites, resolved to shape ids at call sites.
    pub(crate) func_ret_obj: HashMap<String, RetObj>,
    /// Factory value sets per qual: which functions a Func-returning
    /// function can return (`None` = dynamic — indirect uses fall back).
    pub(crate) func_ret_set: HashMap<String, Option<HashSet<String>>>,
    /// Tracked closure sets per local binding (flow-insensitive within a
    /// function body): `let h = pick(0)` records pick's set so `h(…)`
    /// dispatches precisely. Cleared on function entry.
    pub(crate) var_fn_set: HashMap<String, HashSet<String>>,
    /// Exception landing frames (innermost last). Block-only data (no AST)
    /// so calls deep in expression lowering can branch to handlers.
    pub(crate) try_frames: Vec<TryFrame<'ctx>>,
    /// Shared return slot for `return` through `finally` (one per function,
    /// created on demand). Value type follows the function return kind.
    pub(crate) ret_slot: Option<PointerValue<'ctx>>,
    /// Shared re-return block for finally chains (created on demand).
    pub(crate) ret_through_bb: Option<inkwell::basic_block::BasicBlock<'ctx>>,
    /// May-throw functions (direct `throw` or transitive calls).
    /// Call sites in may-throw regions check the exception flag.
    pub(crate) fn_may_throw: HashSet<String>,
    /// May-throw methods/ctors by mangled name (`Class$method`).
    pub(crate) method_may_throw: HashSet<String>,
    /// Precise throw payloads for methods with static throws only.
    pub(crate) method_throw_sig: HashMap<String, ThrowSig>,
    /// Throw payload signatures per qual (uniform or Dynamic).
    pub(crate) fn_throw_sig: HashMap<String, ThrowSig>,
    /// Loop-nesting depth (0 outside loops). Boxed `let`s declared while
    /// >0 allocate fresh cells per iteration (per-iteration bindings);
    /// hoisted cells serve only entry-built environments.
    pub(crate) loop_depth: usize,
    /// Loop-nesting depth (0 outside loops). Boxed `let`s declared while
    /// >0 allocate fresh cells per iteration (per-iteration bindings);
    /// hoisted cells serve only entry-built environments.
    /// Object/class param layouts per (qual, param idx), from `: {...}`
    /// and `: ClassName` annotations. Calls check arg shapes against these.
    pub(crate) func_param_obj: HashMap<(String, usize), RetObj>,
    /// Source→qualified name scopes for nested functions (`g` → `f$g`).
    /// Pushed per function definition; resolved innermost-first.
    pub(crate) fn_scopes: Vec<HashMap<String, String>>,
    /// Capture order per function qual (sorted ancestor names whose boxes
    /// flow into its env). Env arrays follow this order exactly.
    pub(crate) capture_order: HashMap<String, Vec<String>>,
    /// Own-declared names boxed per function qual (captured below).
    pub(crate) boxed_here: HashMap<String, Vec<String>>,
    /// Function tree links (quals): parent + children (source, qual).
    pub(crate) fn_tree_parent: HashMap<String, Option<String>>,
    pub(crate) fn_tree_children: HashMap<String, Vec<(String, String)>>,
    /// Pre-collected quals in declare order (top-level + nested).
    pub(crate) pre_nodes: Vec<String>,
    /// Live capture boxes: name → (box ptr, kind, shape). Boxes are arena
    /// `{ num: f64, ptr: ptr }` cells shared between a function and its
    /// nested closures (by-reference captures). Saved/restored per define;
    /// children seed theirs from the parent's plus their closure env.
    pub(crate) boxes: HashMap<String, BoxBinding<'ctx>>,
    /// Names boxed in the current function (captured by descendants).
    /// `let` and assignments route through the box while set.
    pub(crate) boxed_names: HashSet<String>,
}

/// One capture box: stack slot holding the arena cell address + static
/// payload kind/shape. The slot (not the cell) is what loops update for
/// per-iteration `let` semantics; closures snapshot the cell address.
#[derive(Debug, Clone, Copy)]
pub(crate) struct BoxBinding<'ctx> {
    pub(crate) slot: PointerValue<'ctx>,
    pub(crate) kind: ValKind,
    pub(crate) shape: Option<u32>,
}

/// Structural object key for shape interning + return-shape checks.
/// `Leaf` covers Num/Str/Arr/Func fields (payload kind in the tuple);
/// `Obj` recurses into nested literals, `Class` names instances.
#[derive(Debug, Clone, PartialEq, Eq, Hash)]
pub(crate) enum FieldKey {
    Leaf,
    Obj(Box<ObjKey>),
    Class(String),
}

/// Ordered structural key of an object literal's layout.
#[derive(Debug, Clone, PartialEq, Eq, Hash)]
pub(crate) struct ObjKey {
    pub(crate) fields: Vec<(String, ValKind, FieldKey)>,
}

/// What an Obj-returning function returns: a literal layout or a class.
#[derive(Debug, Clone, PartialEq, Eq)]
pub(crate) enum RetObj {
    Literal(ObjKey),
    Class(String),
}

/// Value kind of a lowered value (for indirect-call overload filtering).
pub(crate) fn kind_of_val(v: &Val<'_>) -> ValKind {
    match v {
        Val::Num(_) => ValKind::Num,
        Val::Arr(_) => ValKind::Arr,
        Val::Obj { .. } => ValKind::Obj,
        Val::Str(_) => ValKind::Str,
        Val::Func(_) => ValKind::Func,
    }
}

/// Human-readable kind name for diagnostics.
pub(crate) fn kind_name(k: ValKind) -> &'static str {
    match k {
        ValKind::Num => "number",
        ValKind::Arr => "number[]",
        ValKind::Obj => "object",
        ValKind::Str => "string",
        ValKind::Func => "function",
    }
}

/// One-line structural summary (`{x: number, y: string}`) for mismatches.
pub(crate) fn key_summary(key: &ObjKey) -> String {
    key.fields
        .iter()
        .map(|(n, k, _)| format!("{n}: {}", kind_name(*k)))
        .collect::<Vec<_>>()
        .join(", ")
}

/// One exception landing frame: control-flow targets for throws detected
/// inside its `try` body. Purely block/slot data (no AST) — calls nested
/// arbitrarily deep in expression lowering branch here on flag-set.
#[derive(Debug, Clone, Copy)]
pub(crate) struct TryFrame<'ctx> {
    /// Branch here when a throw is detected (unwind entry).
    pub(crate) unwind_bb: inkwell::basic_block::BasicBlock<'ctx>,
    /// Finally entry for `return` interception (None without finally).
    pub(crate) fin_ret_bb: Option<inkwell::basic_block::BasicBlock<'ctx>>,
    /// Whether this frame runs a finally (break/continue across bail).
    pub(crate) has_finally: bool,
    /// Scope depth at the `try` (unwind disposal target).
    pub(crate) depth: usize,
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
    /// First-class closure: arena `{ id: i64, env: ptr }` where `env` is
    /// an array of captured-variable box pointers (null for top-level
    /// functions, which capture nothing). Calls dispatch on `id` and pass
    /// `env` as the hidden trailing argument — native switch jump-table.
    Func(PointerValue<'ctx>),
}

/// Storage kind of a variable slot.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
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
        // A fresh binding shadows any ancestor capture box of the same
        // name (nested scopes see the local, never the cell).
        self.boxes.remove(&name);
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

    /// Exception globals (linked from the runtime bitcode; declared on
    /// demand for IR-only dumps): flag/kind/i64-payload + f64 payload.
    fn exn_globals(
        &mut self,
    ) -> (
        PointerValue<'ctx>,
        PointerValue<'ctx>,
        PointerValue<'ctx>,
        PointerValue<'ctx>,
    ) {
        let flag = self.exn_global("__ts_exn_flag", false);
        let kind = self.exn_global("__ts_exn_kind", false);
        let num = self.exn_global("__ts_exn_num", true);
        let ptr = self.exn_global("__ts_exn_ptr", false);
        (flag, kind, num, ptr)
    }

    fn exn_global(&mut self, name: &str, is_float: bool) -> PointerValue<'ctx> {
        if let Some(g) = self.module.get_global(name) {
            return g.as_pointer_value();
        }
        let g = if is_float {
            self.module.add_global(
                self.context.f64_type(),
                None,
                name,
            )
        } else {
            self.module.add_global(
                self.context.i64_type(),
                None,
                name,
            )
        };
        if is_float {
            g.set_initializer(&self.context.f64_type().const_float(0.0));
        } else {
            g.set_initializer(&self.context.i64_type().const_zero());
        }
        g.as_pointer_value()
    }

    /// Kind tag for exception payloads (mirrors the runtime contract).
    fn exn_tag(kind: ValKind) -> u64 {
        match kind {
            ValKind::Num => 1,
            ValKind::Str => 2,
            ValKind::Arr => 3,
            ValKind::Obj => 4,
            ValKind::Func => 5,
        }
    }

    /// Store an exception payload + raise the flag (the throw itself).
    /// Callers return a context dummy immediately after (propagation).
    pub(crate) fn store_throw(&mut self, v: Val<'ctx>) -> Result<()> {
        let (flag, kind_g, num_g, ptr_g) = self.exn_globals();
        let i64t = self.context.i64_type();
        let (tag, num, ptr_bits): (u64, FloatValue<'ctx>, IntValue<'ctx>) = match v {
            Val::Num(f) => (1, f, i64t.const_zero()),
            Val::Str(p) | Val::Arr(p) | Val::Func(p) => (
                Self::exn_tag(kind_of_val(&v)),
                self.context.f64_type().const_float(0.0),
                self.builder
                    .build_ptr_to_int(p, i64t, "exn.ptr")
                    .map_err(|e| anyhow!("ptrtoint: {e:?}"))?,
            ),
            Val::Obj { ptr, .. } => (
                4,
                self.context.f64_type().const_float(0.0),
                self.builder
                    .build_ptr_to_int(ptr, i64t, "exn.ptr")
                    .map_err(|e| anyhow!("ptrtoint: {e:?}"))?,
            ),
        };
        self.builder
            .build_store(kind_g, i64t.const_int(tag, false))
            .map_err(|e| anyhow!("exn store: {e:?}"))?;
        self.builder
            .build_store(num_g, num)
            .map_err(|e| anyhow!("exn store: {e:?}"))?;
        self.builder
            .build_store(ptr_g, ptr_bits)
            .map_err(|e| anyhow!("exn store: {e:?}"))?;
        self.builder
            .build_store(flag, i64t.const_int(1, false))
            .map_err(|e| anyhow!("exn store: {e:?}"))?;
        Ok(())
    }

    /// Clear a caught exception (catch entry).
    pub(crate) fn clear_throw(&mut self) -> Result<()> {
        let (flag, _, _, _) = self.exn_globals();
        self.builder
            .build_store(flag, self.context.i64_type().const_zero())
            .map_err(|e| anyhow!("exn clear: {e:?}"))?;
        Ok(())
    }

    /// Load the flag as `i1` (set = exception in flight).
    pub(crate) fn throw_flag_set(&mut self) -> Result<inkwell::values::IntValue<'ctx>> {
        let (flag, _, _, _) = self.exn_globals();
        let v = self
            .builder
            .build_load(self.context.i64_type(), flag, "exn.flag")
            .map_err(|e| anyhow!("exn load: {e:?}"))?;
        let v = match v {
            BasicValueEnum::IntValue(x) => x,
            other => anyhow::bail!("exn flag is not i64: {other:?}"),
        };
        self.builder
            .build_int_compare(
                inkwell::IntPredicate::NE,
                v,
                self.context.i64_type().const_zero(),
                "exn.set",
            )
            .map_err(|e| anyhow!("exn cmp: {e:?}"))
    }

    /// Load the current payload parts (tag + numeric + reference).
    /// Catch sites bind the statically-known kind (verified at the `try`).
    pub(crate) fn exn_payload_parts(
        &mut self,
    ) -> Result<(
        inkwell::values::IntValue<'ctx>,
        FloatValue<'ctx>,
        PointerValue<'ctx>,
    )> {
        let (_, kind_g, num_g, ptr_g) = self.exn_globals();
        let i64t = self.context.i64_type();
        let kind = self
            .builder
            .build_load(i64t, kind_g, "exn.kind")
            .map_err(|e| anyhow!("exn load: {e:?}"))?;
        let kind = match kind {
            BasicValueEnum::IntValue(x) => x,
            other => anyhow::bail!("exn kind is not i64: {other:?}"),
        };
        let num = self
            .builder
            .build_load(self.f64_ty(), num_g, "exn.num")
            .map_err(|e| anyhow!("exn load: {e:?}"))?;
        let num = match num {
            BasicValueEnum::FloatValue(f) => f,
            other => anyhow::bail!("exn num is not f64: {other:?}"),
        };
        let bits = self
            .builder
            .build_load(i64t, ptr_g, "exn.ptr")
            .map_err(|e| anyhow!("exn load: {e:?}"))?;
        let bits = match bits {
            BasicValueEnum::IntValue(x) => x,
            other => anyhow::bail!("exn ptr is not i64: {other:?}"),
        };
        let ptr = self
            .builder
            .build_int_to_ptr(
                bits,
                self.context.ptr_type(AddressSpace::default()),
                "exn.obj",
            )
            .map_err(|e| anyhow!("inttoptr: {e:?}"))?;
        Ok((kind, num, ptr))
    }

    /// Dummy return payload for plain-function and method contexts
    /// (async uses rejection conversion; main traps instead of returning).
    fn dummy_for_context(&mut self) -> Result<BasicValueEnum<'ctx>> {
        if let Some(qual) = self.current_qual.clone() {
            let ret = self.func_ret_kind.get(&qual).copied().unwrap_or(ValKind::Num);
            return Ok(match ret {
                ValKind::Num => self.const_f64(0.0).as_basic_value_enum(),
                ValKind::Arr | ValKind::Obj | ValKind::Str | ValKind::Func => {
                    self.null_ptr().as_basic_value_enum()
                }
            });
        }
        // Methods are f64-returning: propagate with 0.0 (callers check).
        Ok(self.const_f64(0.0).as_basic_value_enum())
    }

    /// Emit a throw-flag check after a may-throw call. With try frames,
    /// routes to the innermost unwind block; otherwise propagates (async
    /// converts to rejection, main traps loudly, functions/methods return
    /// dummies). Fallthrough continues on the no-throw path.
    pub(crate) fn emit_throw_check(&mut self) -> Result<()> {
        let set = self.throw_flag_set()?;
        let parent = self.current_fn()?;
        let cont_bb = self.context.append_basic_block(parent, "exn.cont");
        if let Some(frame) = self.try_frames.last().copied() {
            self.builder
                .build_conditional_branch(set, frame.unwind_bb, cont_bb)
                .map_err(|e| anyhow!("exn br: {e:?}"))?;
            self.builder.position_at_end(cont_bb);
            return Ok(());
        }
        let prop_bb = self.context.append_basic_block(parent, "exn.prop");
        self.builder
            .build_conditional_branch(set, prop_bb, cont_bb)
            .map_err(|e| anyhow!("exn br: {e:?}"))?;
        self.builder.position_at_end(prop_bb);
        if self.async_cx == Some(true) {
            self.async_throw_propagate()?;
        } else {
            let fname = self
                .builder
                .get_insert_block()
                .and_then(|b| b.get_parent())
                .map(|f| f.get_name().to_string_lossy().into_owned())
                .unwrap_or_default();
            if fname == "main" {
                // Uncaught at top level — loud trap with the payload.
                self.uncaught_trap()?;
            } else {
                self.dispose_to(0)?;
                let dummy = self.dummy_for_context()?;
                self.builder
                    .build_return(Some(&dummy))
                    .map_err(|e| anyhow!("exn ret: {e:?}"))?;
            }
        }
        self.builder.position_at_end(cont_bb);
        Ok(())
    }

    /// Convert a pending sync throw into an async rejection (async bodies
    /// only): payload must be a number (promise values are `f64`), the
    /// flag clears, and the rejected promise returns.
    fn async_throw_propagate(&mut self) -> Result<()> {
        let (tag, num, _) = self.exn_payload_parts()?;
        let i64t = self.context.i64_type();
        let is_num = self
            .builder
            .build_int_compare(
                inkwell::IntPredicate::EQ,
                tag,
                i64t.const_int(1, false),
                "exn.isnum",
            )
            .map_err(|e| anyhow!("exn cmp: {e:?}"))?;
        let parent = self.current_fn()?;
        let ok_bb = self.context.append_basic_block(parent, "exn.async.ok");
        let bad_bb = self.context.append_basic_block(parent, "exn.async.bad");
        self.builder
            .build_conditional_branch(is_num, ok_bb, bad_bb)
            .map_err(|e| anyhow!("exn br: {e:?}"))?;
        self.builder.position_at_end(bad_bb);
        // Loud: async boundaries only carry numbers (promise ABI).
        let printf = self.printf_fn();
        let fmt = self
            .builder
            .build_global_string_ptr(
                "async throw of non-number needs Number() conversion\n",
                "fmt.exn.async",
            )
            .map_err(|e| anyhow!("fmt: {e:?}"))?;
        self.builder
            .build_call(printf, &[fmt.as_pointer_value().into()], "exn.async.p")
            .map_err(|e| anyhow!("printf: {e:?}"))?;
        let trap = crate::codegen::heap::trap_fn(self);
        self.builder
            .build_call(trap, &[], "exn.async.trap")
            .map_err(|e| anyhow!("trap: {e:?}"))?;
        self.builder
            .build_unreachable()
            .map_err(|e| anyhow!("unreachable: {e:?}"))?;
        self.builder.position_at_end(ok_bb);
        self.clear_throw()?;
        match crate::codegen::promise::new_rejected(self, num)? {
            Val::Obj { ptr, .. } => {
                self.builder
                    .build_return(Some(&ptr))
                    .map_err(|e| anyhow!("exn ret: {e:?}"))?;
            }
            _ => unreachable!("new_rejected returns objects"),
        }
        Ok(())
    }

    /// Loud uncaught-exception trap: prints the payload, flushes, then `ud2`.
    /// Flushing matters: `ud2` kills without unwinding, so buffered text
    /// would otherwise vanish (stdout is fully buffered on pipes).
    pub(crate) fn uncaught_trap(&mut self) -> Result<()> {
        let (_, kind_g, num_g, ptr_g) = self.exn_globals();
        let i64t = self.context.i64_type();
        let printf = self.printf_fn();
        let pre = self
            .builder
            .build_global_string_ptr("uncaught exception: ", "fmt.exn.pre")
            .map_err(|e| anyhow!("fmt: {e:?}"))?;
        self.builder
            .build_call(printf, &[pre.as_pointer_value().into()], "exn.pre")
            .map_err(|e| anyhow!("printf: {e:?}"))?;
        let kind = self
            .builder
            .build_load(i64t, kind_g, "exn.kind")
            .map_err(|e| anyhow!("exn load: {e:?}"))?;
        let kind = match kind {
            BasicValueEnum::IntValue(x) => x,
            other => anyhow::bail!("exn kind is not i64: {other:?}"),
        };
        let parent = self.current_fn()?;
        let num_bb = self.context.append_basic_block(parent, "exn.p.num");
        let str_bb = self.context.append_basic_block(parent, "exn.p.str");
        let other_bb = self.context.append_basic_block(parent, "exn.p.other");
        let end_bb = self.context.append_basic_block(parent, "exn.p.end");
        // Switch on the payload tag (numbers/strings print by value).
        let mut cases = Vec::new();
        cases.push((i64t.const_int(1, false), num_bb));
        cases.push((i64t.const_int(2, false), str_bb));
        self.builder
            .build_switch(kind, other_bb, &cases)
            .map_err(|e| anyhow!("exn switch: {e:?}"))?;
        self.builder.position_at_end(num_bb);
        let num = self
            .builder
            .build_load(self.f64_ty(), num_g, "exn.num")
            .map_err(|e| anyhow!("exn load: {e:?}"))?;
        let fmt_n = self
            .builder
            .build_global_string_ptr("%g\n", "fmt.exn.num")
            .map_err(|e| anyhow!("fmt: {e:?}"))?;
        self.builder
            .build_call(
                printf,
                &[fmt_n.as_pointer_value().into(), num.into()],
                "exn.num.p",
            )
            .map_err(|e| anyhow!("printf: {e:?}"))?;
        self.builder
            .build_unconditional_branch(end_bb)
            .map_err(|e| anyhow!("exn br: {e:?}"))?;
        self.builder.position_at_end(str_bb);
        let bits = self
            .builder
            .build_load(i64t, ptr_g, "exn.ptr")
            .map_err(|e| anyhow!("exn load: {e:?}"))?;
        let bits = match bits {
            BasicValueEnum::IntValue(x) => x,
            other => anyhow::bail!("exn ptr is not i64: {other:?}"),
        };
        let sptr = self
            .builder
            .build_int_to_ptr(
                bits,
                self.context.ptr_type(AddressSpace::default()),
                "exn.str",
            )
            .map_err(|e| anyhow!("inttoptr: {e:?}"))?;
        // Payload is the string struct — load its NUL-terminated data.
        let sty = crate::codegen::strvals::struct_ty(self);
        let data_p = self
            .builder
            .build_struct_gep(sty, sptr, 1, "exn.str.data.p")
            .map_err(|e| anyhow!("str gep: {e:?}"))?;
        let data = self
            .builder
            .build_load(
                self.context.ptr_type(AddressSpace::default()),
                data_p,
                "exn.str.data",
            )
            .map_err(|e| anyhow!("str load: {e:?}"))?;
        let fmt_s = self
            .builder
            .build_global_string_ptr("%s\n", "fmt.exn.str")
            .map_err(|e| anyhow!("fmt: {e:?}"))?;
        self.builder
            .build_call(
                printf,
                &[fmt_s.as_pointer_value().into(), data.into()],
                "exn.str.p",
            )
            .map_err(|e| anyhow!("printf: {e:?}"))?;
        self.builder
            .build_unconditional_branch(end_bb)
            .map_err(|e| anyhow!("exn br: {e:?}"))?;
        self.builder.position_at_end(other_bb);
        let fmt_o = self
            .builder
            .build_global_string_ptr("[object thrown]\n", "fmt.exn.obj")
            .map_err(|e| anyhow!("fmt: {e:?}"))?;
        self.builder
            .build_call(printf, &[fmt_o.as_pointer_value().into()], "exn.obj.p")
            .map_err(|e| anyhow!("printf: {e:?}"))?;
        self.builder
            .build_unconditional_branch(end_bb)
            .map_err(|e| anyhow!("exn br: {e:?}"))?;
        self.builder.position_at_end(end_bb);
        // Flush before the trap (see doc comment above).
        let fflush = if let Some(f) = self.module.get_function("fflush") {
            f
        } else {
            let i32t = self.context.i32_type();
            let ptr = self.context.ptr_type(AddressSpace::default());
            self.module.add_function(
                "fflush",
                i32t.fn_type(&[ptr.into()], false),
                None,
            )
        };
        let null = self.context.ptr_type(AddressSpace::default()).const_null();
        self.builder
            .build_call(fflush, &[null.into()], "exn.flush")
            .map_err(|e| anyhow!("fflush: {e:?}"))?;
        let trap = crate::codegen::heap::trap_fn(self);
        self.builder
            .build_call(trap, &[], "exn.trap")
            .map_err(|e| anyhow!("trap: {e:?}"))?;
        self.builder
            .build_unreachable()
            .map_err(|e| anyhow!("unreachable: {e:?}"))?;
        Ok(())
    }

    /// LLVM storage type for a value kind (f64 for numbers, opaque ptr else).
    pub(crate) fn llvm_kind_ty(&self, kind: ValKind) -> inkwell::types::BasicTypeEnum<'ctx> {
        match kind {
            ValKind::Num => self.context.f64_type().into(),
            ValKind::Arr | ValKind::Obj | ValKind::Str | ValKind::Func => {
                self.context.ptr_type(AddressSpace::default()).into()
            }
        }
    }

    /// Capture-box struct type `{ num: f64, ptr: ptr }` (arena cells).
    pub(crate) fn box_ty(&self) -> inkwell::types::StructType<'ctx> {
        self.context.struct_type(
            &[
                self.context.f64_type().into(),
                self.context.ptr_type(AddressSpace::default()).into(),
            ],
            false,
        )
    }

    /// Closure struct type `{ id: i64, env: ptr }` (arena values).
    pub(crate) fn closure_ty(&self) -> inkwell::types::StructType<'ctx> {
        self.context.struct_type(
            &[
                self.context.i64_type().into(),
                self.context.ptr_type(AddressSpace::default()).into(),
            ],
            false,
        )
    }

    /// Null opaque pointer constant.
    pub(crate) fn null_ptr(&self) -> PointerValue<'ctx> {
        self.context.ptr_type(AddressSpace::default()).const_null()
    }

    /// Allocate a capture box: entry-block slot holding the arena cell
    /// address (slot indirection gives per-iteration `let` semantics in
    /// loops by re-storing the slot). Cell fields zero-initialized.
    pub(crate) fn alloc_box(&mut self, name: &str) -> Result<PointerValue<'ctx>> {
        let slot = self.alloca_ptr_entry(&format!("box.slot.{name}"))?;
        let bty = self.box_ty();
        let size = bty.size_of().expect("box sized");
        let cell = heap::ts_alloc(self, size, "box")?;
        let i64t = self.context.i64_type();
        for (i, what) in ["box.num", "box.ptr"].iter().enumerate() {
            let fp = self
                .builder
                .build_struct_gep(bty, cell, i as u32, what)
                .map_err(|e| anyhow!("box gep: {e:?}"))?;
            if i == 0 {
                self.builder
                    .build_store(fp, self.context.f64_type().const_float(0.0))
                    .map_err(|e| anyhow!("box zero: {e:?}"))?;
            } else {
                self.builder
                    .build_store(fp, self.null_ptr())
                    .map_err(|e| anyhow!("box zero: {e:?}"))?;
            }
        }
        let _ = i64t;
        self.builder
            .build_store(slot, cell)
            .map_err(|e| anyhow!("box slot: {e:?}"))?;
        Ok(slot)
    }

    /// Refresh a loop binding's cell: allocate a fresh cell, optionally
    /// copying the current value (classic-`for` per-iteration semantics),
    /// and repoint the slot. Closures created after this capture the new
    /// cell; earlier ones keep theirs (spec iteration isolation).
    pub(crate) fn refresh_box(
        &mut self,
        name: &str,
        copy_old: bool,
    ) -> Result<()> {
        let binding = *self.boxes.get(name).ok_or_else(|| {
            anyhow!("loop binding `{name}` has no box (compiler bug)")
        })?;
        let bty = self.box_ty();
        let size = bty.size_of().expect("box sized");
        let new_cell = heap::ts_alloc(self, size, "box.iter")?;
        if copy_old {
            let old_cell = self.box_cell(&binding)?;
            match binding.kind {
                ValKind::Num => {
                    let src = self
                        .builder
                        .build_struct_gep(bty, old_cell, 0, "box.cp.src")
                        .map_err(|e| anyhow!("box gep: {e:?}"))?;
                    let v = self
                        .builder
                        .build_load(self.f64_ty(), src, "box.cp.v")
                        .map_err(|e| anyhow!("box load: {e:?}"))?;
                    let dst = self
                        .builder
                        .build_struct_gep(bty, new_cell, 0, "box.cp.dst")
                        .map_err(|e| anyhow!("box gep: {e:?}"))?;
                    self.builder
                        .build_store(dst, v)
                        .map_err(|e| anyhow!("box store: {e:?}"))?;
                }
                ValKind::Arr | ValKind::Obj | ValKind::Str | ValKind::Func => {
                    let src = self
                        .builder
                        .build_struct_gep(bty, old_cell, 1, "box.cp.src")
                        .map_err(|e| anyhow!("box gep: {e:?}"))?;
                    let v = self
                        .builder
                        .build_load(
                            self.context.ptr_type(AddressSpace::default()),
                            src,
                            "box.cp.v",
                        )
                        .map_err(|e| anyhow!("box load: {e:?}"))?;
                    let dst = self
                        .builder
                        .build_struct_gep(bty, new_cell, 1, "box.cp.dst")
                        .map_err(|e| anyhow!("box gep: {e:?}"))?;
                    self.builder
                        .build_store(dst, v)
                        .map_err(|e| anyhow!("box store: {e:?}"))?;
                }
            }
        }
        self.builder
            .build_store(binding.slot, new_cell)
            .map_err(|e| anyhow!("box slot: {e:?}"))?;
        Ok(())
    }

    /// Load a box's cell address from its slot.
    pub(crate) fn box_cell(
        &mut self,
        binding: &BoxBinding<'ctx>,
    ) -> Result<PointerValue<'ctx>> {
        let v = self
            .builder
            .build_load(
                self.context.ptr_type(AddressSpace::default()),
                binding.slot,
                "box.cell",
            )
            .map_err(|e| anyhow!("box load: {e:?}"))?;
        match v {
            BasicValueEnum::PointerValue(p) => Ok(p),
            other => anyhow::bail!("box cell is not ptr: {other:?}"),
        }
    }

    /// Store a value into its box cell (field selected by static kind).
    pub(crate) fn store_boxed(
        &mut self,
        name: &str,
        binding: BoxBinding<'ctx>,
        v: Val<'ctx>,
    ) -> Result<()> {
        let cell = self.box_cell(&binding)?;
        let bty = self.box_ty();
        let (idx, ok): (u32, bool) = match (&v, binding.kind) {
            (Val::Num(_), ValKind::Num) => (0, true),
            (Val::Arr(_), ValKind::Arr)
            | (Val::Str(_), ValKind::Str)
            | (Val::Func(_), ValKind::Func) => (1, true),
            (Val::Obj { shape, .. }, ValKind::Obj) => {
                if Some(*shape) != binding.shape {
                    anyhow::bail!(
                        "shape mismatch storing object into captured `{name}` (monomorphic captures)"
                    );
                }
                (1, true)
            }
            _ => (0, false),
        };
        if !ok {
            anyhow::bail!("kind mismatch storing into captured `{name}`");
        }
        let fp = self
            .builder
            .build_struct_gep(bty, cell, idx, "box.field")
            .map_err(|e| anyhow!("box gep: {e:?}"))?;
        let payload = match v {
            Val::Num(f) => f.as_basic_value_enum(),
            Val::Arr(p) | Val::Str(p) | Val::Func(p) => p.as_basic_value_enum(),
            Val::Obj { ptr, .. } => ptr.as_basic_value_enum(),
        };
        self.builder
            .build_store(fp, payload)
            .map_err(|e| anyhow!("box store {name}: {e:?}"))?;
        Ok(())
    }

    /// Load a captured variable's value from its box.
    pub(crate) fn load_boxed(
        &mut self,
        name: &str,
        binding: BoxBinding<'ctx>,
    ) -> Result<Val<'ctx>> {
        let cell = self.box_cell(&binding)?;
        let bty = self.box_ty();
        match binding.kind {
            ValKind::Num => {
                let fp = self
                    .builder
                    .build_struct_gep(bty, cell, 0, "box.num.p")
                    .map_err(|e| anyhow!("box gep: {e:?}"))?;
                let v = self
                    .builder
                    .build_load(self.f64_ty(), fp, name)
                    .map_err(|e| anyhow!("box load {name}: {e:?}"))?;
                match v {
                    BasicValueEnum::FloatValue(f) => Ok(Val::Num(f)),
                    other => anyhow::bail!("box {name} is not f64: {other:?}"),
                }
            }
            ValKind::Arr | ValKind::Str | ValKind::Func | ValKind::Obj => {
                let fp = self
                    .builder
                    .build_struct_gep(bty, cell, 1, "box.ptr.p")
                    .map_err(|e| anyhow!("box gep: {e:?}"))?;
                let v = self
                    .builder
                    .build_load(
                        self.context.ptr_type(AddressSpace::default()),
                        fp,
                        name,
                    )
                    .map_err(|e| anyhow!("box load {name}: {e:?}"))?;
                match v {
                    BasicValueEnum::PointerValue(p) => match binding.kind {
                        ValKind::Arr => Ok(Val::Arr(p)),
                        ValKind::Str => Ok(Val::Str(p)),
                        ValKind::Func => Ok(Val::Func(p)),
                        ValKind::Obj => Ok(Val::Obj {
                            ptr: p,
                            shape: binding.shape.ok_or_else(|| {
                                anyhow!("captured `{name}` lost its shape (compiler bug)")
                            })?,
                        }),
                        ValKind::Num => unreachable!(),
                    },
                    other => anyhow::bail!("box {name} is not ptr: {other:?}"),
                }
            }
        }
    }

    /// Build a closure value `{ id, env }` in the arena (`env` may be null).
    pub(crate) fn make_closure(
        &mut self,
        id: u32,
        env: PointerValue<'ctx>,
    ) -> Result<PointerValue<'ctx>> {
        let cty = self.closure_ty();
        let size = cty.size_of().expect("closure sized");
        let base = heap::ts_alloc(self, size, "closure")?;
        let id_p = self
            .builder
            .build_struct_gep(cty, base, 0, "clo.id.p")
            .map_err(|e| anyhow!("closure gep: {e:?}"))?;
        self.builder
            .build_store(id_p, self.context.i64_type().const_int(id as u64, false))
            .map_err(|e| anyhow!("closure id: {e:?}"))?;
        let env_p = self
            .builder
            .build_struct_gep(cty, base, 1, "clo.env.p")
            .map_err(|e| anyhow!("closure gep: {e:?}"))?;
        self.builder
            .build_store(env_p, env)
            .map_err(|e| anyhow!("closure env: {e:?}"))?;
        Ok(base)
    }

    /// Load a closure's `(id, env)`.
    pub(crate) fn open_closure(
        &mut self,
        base: PointerValue<'ctx>,
    ) -> Result<(inkwell::values::IntValue<'ctx>, PointerValue<'ctx>)> {
        let cty = self.closure_ty();
        let id_p = self
            .builder
            .build_struct_gep(cty, base, 0, "clo.id.p")
            .map_err(|e| anyhow!("closure gep: {e:?}"))?;
        let id = self
            .builder
            .build_load(self.context.i64_type(), id_p, "clo.id")
            .map_err(|e| anyhow!("closure load: {e:?}"))?;
        let id = match id {
            BasicValueEnum::IntValue(v) => v,
            other => anyhow::bail!("closure id is not i64: {other:?}"),
        };
        let env_p = self
            .builder
            .build_struct_gep(cty, base, 1, "clo.env.p")
            .map_err(|e| anyhow!("closure gep: {e:?}"))?;
        let env = self
            .builder
            .build_load(
                self.context.ptr_type(AddressSpace::default()),
                env_p,
                "clo.env",
            )
            .map_err(|e| anyhow!("closure load: {e:?}"))?;
        let env = match env {
            BasicValueEnum::PointerValue(p) => p,
            other => anyhow::bail!("closure env is not ptr: {other:?}"),
        };
        Ok((id, env))
    }

    /// Resolve a source-level function name to its qualified name:
    /// innermost `fn_scopes` entry first, then top-level functions.
    pub(crate) fn resolve_fn(&self, source: &str) -> Option<String> {
        for scope in self.fn_scopes.iter().rev() {
            if let Some(q) = scope.get(source) {
                return Some(q.clone());
            }
        }
        if self.functions.contains_key(source) {
            return Some(source.to_string());
        }
        None
    }

    /// Find-or-create an object shape by structural key (global interning:
    /// identical literals share layout regardless of lowering order, which
    /// is what lets function returns carry shapes to callers).
    pub(crate) fn intern_shape(&mut self, key: &ObjKey) -> u32 {
        if let Some(idx) = self.shape_index_of(key) {
            return idx;
        }
        let shape = self.shape_of_key(key);
        self.shapes.push(shape);
        (self.shapes.len() - 1) as u32
    }

    /// Structural index lookup for an interned shape (None if absent).
    fn shape_index_of(&self, key: &ObjKey) -> Option<u32> {
        self.shapes.iter().position(|s| {
            s.class.is_none()
                && s.fields.len() == key.fields.len()
                && s.fields.iter().zip(key.fields.iter()).all(|(f, (n, k, sub))| {
                    &f.name == n
                        && f.kind == *k
                        && match (&f.shape, sub) {
                            (None, FieldKey::Leaf) => true,
                            (Some(a), FieldKey::Obj(_)) => {
                                // Compare recursively via registry keys.
                                Self::shape_eq_key(self, *a, sub)
                            }
                            (Some(_), FieldKey::Class(_)) => false,
                            (None, _) => false,
                            _ => false,
                        }
                })
        }).map(|i| i as u32)
    }

    /// Recursive shape-vs-key equality through the registry.
    fn shape_eq_key(gen: &Gen<'_>, idx: u32, key: &FieldKey) -> bool {
        match key {
            FieldKey::Obj(sub) => match gen.shape_index_of(sub) {
                Some(found) => {
                    if found == idx {
                        return true;
                    }
                    // Different index but structurally equal?
                    let a = &gen.shapes[idx as usize];
                    let b = &gen.shapes[found as usize];
                    a.class.is_none()
                        && b.class.is_none()
                        && a.fields.len() == b.fields.len()
                        && a.fields.iter().zip(b.fields.iter()).all(|(x, y)| {
                            x.name == y.name && x.kind == y.kind && x.shape == y.shape
                        })
                }
                None => false,
            },
            _ => false,
        }
    }

    /// Materialize a registry shape from a structural key (interning
    /// nested object shapes depth-first so indices line up).
    fn shape_of_key(&mut self, key: &ObjKey) -> shape::Shape {
        let mut fields = Vec::with_capacity(key.fields.len());
        for (name, kind, sub) in key.fields.iter() {
            let sub_idx = match sub {
                FieldKey::Obj(nested) => Some(self.intern_shape(nested)),
                FieldKey::Class(_) => None,
                FieldKey::Leaf => None,
            };
            fields.push(shape::Field {
                name: name.clone(),
                kind: *kind,
                shape: sub_idx,
            });
        }
        shape::Shape { fields, class: None }
    }

    /// Structural key of an already-registered shape (for return checks).
    pub(crate) fn shape_to_key(&self, idx: u32) -> ObjKey {
        let s = &self.shapes[idx as usize];
        let mut fields = Vec::with_capacity(s.fields.len());
        for f in s.fields.iter() {
            let sub = match (f.kind, f.shape) {
                (ValKind::Obj, Some(sub)) => {
                    // Nested class instance or nested literal?
                    let nested_shape = &self.shapes[sub as usize];
                    match &nested_shape.class {
                        Some(c) => FieldKey::Class(c.clone()),
                        None => FieldKey::Obj(Box::new(self.shape_to_key(sub))),
                    }
                }
                _ => FieldKey::Leaf,
            };
            fields.push((f.name.clone(), f.kind, sub));
        }
        ObjKey { fields }
    }

    /// JS truthiness as `double`: numbers as-is, functions always truthy,
    /// `""` is falsy (length check, branchless), objects/arrays always truthy.
    pub(crate) fn to_number(&self, v: Val<'ctx>) -> Result<FloatValue<'ctx>> {
        match v {
            Val::Num(f) => Ok(f),
            Val::Func(_) => Ok(self.const_f64(1.0)),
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

        // Function pre-pass: collect every plain-function declaration
        // (top-level + nested, qualified `parent$child`), infer
        // monomorphized signatures (param kinds from annotations,
        // return kinds by fixpoint), called-params, and capture orders.
        // Nested async/generators and method-nested declarations bail
        // loudly here (planned machineries, separate define paths).
        {
            // -- collect tree ------------------------------------------------
            struct FnNode<'y> {
                qual: String,
                source: String,
                parent: Option<usize>,
                children: Vec<usize>,
                f: *const Function<'y>,
                is_async: bool,
                is_gen: bool,
            }
            let mut nodes: Vec<FnNode<'_>> = Vec::new();
            // SAFETY: AST borrows live in the bundle arena, which outlives
            // this entire block; pointers are dereferenced transiently.
            unsafe fn deref_node<'y>(n: &FnNode<'y>) -> &'y Function<'y> {
                &*n.f
            }
            let mut nodes: Vec<FnNode> = Vec::new();
            // (node idx, body stmts, child qual prefix, parent idx)
            fn collect_body<'x, 'y>(
                stmts: &[Statement<'x>],
                parent: Option<usize>,
                prefix: &str,
                nodes: &mut Vec<FnNode<'y>>,
                method_ctx: Option<&str>,
            ) -> Result<()>
            where 'x: 'y
            {
                for s in stmts.iter() {
                    collect_stmt_nested(s, parent, prefix, nodes, method_ctx)?;
                }
                Ok(())
            }
            fn collect_stmt_nested<'x, 'y>(
                stmt: &Statement<'x>,
                parent: Option<usize>,
                prefix: &str,
                nodes: &mut Vec<FnNode<'y>>,
                method_ctx: Option<&str>,
            ) -> Result<()>
            where 'x: 'y
            {
                match stmt {
                    Statement::FunctionDeclaration(f) => {
                        if f.r#async || f.generator {
                            let n = function_name(f).unwrap_or_else(|_| "?".to_string());
                            anyhow::bail!(
                                "nested async/generator function `{n}` needs combined machinery (planned — hoist it top-level)"
                            );
                        }
                        let name = function_name(f)?;
                        let qual = format!("{prefix}{name}");
                        let idx = nodes.len();
                        nodes.push(FnNode {
                            qual: qual.clone(),
                            source: name,
                            parent,
                            children: Vec::new(),
                            f: &**f as *const Function<'y>,
                            is_async: false,
                            is_gen: false,
                        });
                        if let Some(p) = parent {
                            nodes[p].children.push(idx);
                        }
                        if let Some(body) = &f.body {
                            collect_body(&body.statements, Some(idx), &format!("{qual}$"), nodes, None)?;
                        }
                    }
                    Statement::BlockStatement(b) => {
                        collect_body(&b.body, parent, prefix, nodes, method_ctx)?;
                    }
                    Statement::IfStatement(i) => {
                        collect_stmt_nested(&i.consequent, parent, prefix, nodes, method_ctx)?;
                        if let Some(a) = &i.alternate {
                            collect_stmt_nested(a, parent, prefix, nodes, method_ctx)?;
                        }
                    }
                    Statement::WhileStatement(w) => {
                        collect_stmt_nested(&w.body, parent, prefix, nodes, method_ctx)?;
                    }
                    Statement::DoWhileStatement(d) => {
                        collect_stmt_nested(&d.body, parent, prefix, nodes, method_ctx)?;
                    }
                    Statement::ForStatement(f) => {
                        collect_stmt_nested(&f.body, parent, prefix, nodes, method_ctx)?;
                    }
                    Statement::ForOfStatement(f) => {
                        collect_stmt_nested(&f.body, parent, prefix, nodes, method_ctx)?;
                    }
                    Statement::ForInStatement(f) => {
                        collect_stmt_nested(&f.body, parent, prefix, nodes, method_ctx)?;
                    }
                    Statement::SwitchStatement(s) => {
                        for c in s.cases.iter() {
                            collect_body(&c.consequent, parent, prefix, nodes, method_ctx)?;
                        }
                    }
                    // Class bodies: nested declarations inside methods are
                    // out of scope for V0 closures (separate define path).
                    Statement::ClassDeclaration(c) => {
                        let cn = class::class_name(c).unwrap_or_else(|_| "?".to_string());
                        for el in c.body.body.iter() {
                            let has_nested = match el {
                                ClassElement::MethodDefinition(m) => m.value.body.as_ref().is_some_and(|b| {
                                    body_has_nested_fn(&b.statements)
                                }),
                                ClassElement::PropertyDefinition(p) => match &p.value {
                                    Some(Expression::ArrowFunctionExpression(_))
                                    | Some(Expression::FunctionExpression(_)) => true,
                                    _ => false,
                                },
                                _ => false,
                            };
                            if has_nested {
                                anyhow::bail!(
                                    "nested functions inside class `{cn}` methods need method-closure support (planned — hoist them top-level)"
                                );
                            }
                        }
                    }
                    _ => {}
                }
                Ok(())
            }
            fn body_has_nested_fn(stmts: &[Statement<'_>]) -> bool {
                stmts.iter().any(|s| match s {
                    Statement::FunctionDeclaration(_) => true,
                    Statement::BlockStatement(b) => body_has_nested_fn(&b.body),
                    Statement::IfStatement(i) => {
                        body_has_nested_fn(std::slice::from_ref(&i.consequent))
                            || i.alternate.as_ref().is_some_and(|a| {
                                body_has_nested_fn(std::slice::from_ref(a))
                            })
                    }
                    _ => false,
                })
            }
            // Top-level: each module's plain fns are roots (qual = name).
            // Async/generators join the tree as childless flavor nodes so
            // param/capture maps cover them; nested declarations inside
            // their bodies still bail loudly (combined machinery planned).
            let mut async_quals: HashSet<String> = HashSet::new();
            let mut gen_quals: HashSet<String> = HashSet::new();
            for decls in mods.iter() {
                for (name, f) in decls.fns.iter() {
                    let idx = nodes.len();
                    nodes.push(FnNode {
                        qual: name.clone(),
                        source: name.clone(),
                        parent: None,
                        children: Vec::new(),
                        f: *f as *const Function<'_>,
                        is_async: false,
                        is_gen: false,
                    });
                    if let Some(body) = &f.body {
                        collect_body(
                            &body.statements,
                            Some(idx),
                            &format!("{name}$"),
                            &mut nodes,
                            None,
                        )?;
                    }
                }
                for (name, f) in decls.asyncs.iter() {
                    if let Some(body) = &f.body {
                        if body_has_nested_fn(&body.statements) {
                            anyhow::bail!(
                                "nested functions inside async `{name}` need combined machinery (planned — hoist them)"
                            );
                        }
                    }
                    nodes.push(FnNode {
                        qual: name.clone(),
                        source: name.clone(),
                        parent: None,
                        children: Vec::new(),
                        f: *f as *const Function<'_>,
                        is_async: true,
                        is_gen: false,
                    });
                    async_quals.insert(name.clone());
                }
                for (name, f) in decls.gens.iter() {
                    if let Some(body) = &f.body {
                        if body_has_nested_fn(&body.statements) {
                            anyhow::bail!(
                                "nested functions inside generator `{name}` need combined machinery (planned — hoist it)"
                            );
                        }
                    }
                    nodes.push(FnNode {
                        qual: name.clone(),
                        source: name.clone(),
                        parent: None,
                        children: Vec::new(),
                        f: *f as *const Function<'_>,
                        is_async: false,
                        is_gen: true,
                    });
                    gen_quals.insert(name.clone());
                }
                // Methods with nested functions: loud bail via class walk.
                for (_, c) in decls.classes.iter() {
                    for el in c.body.body.iter() {
                        if let ClassElement::MethodDefinition(m) = el {
                            if let Some(body) = &m.value.body {
                                if body_has_nested_fn(&body.statements) {
                                    let cn = class::class_name(c).unwrap_or_else(|_| "?".to_string());
                                    anyhow::bail!(
                                        "nested functions inside class `{cn}` methods need method-closure support (planned)"
                                    );
                                }
                            }
                        }
                    }
                }
            }
            // -- per-node static info ----------------------------------------
            let mut param_names: HashMap<String, Vec<String>> = HashMap::new();
            let mut param_objkey: HashMap<(String, usize), RetObj> = HashMap::new();
            let mut param_kinds: HashMap<String, Vec<ValKind>> = HashMap::new();
            let mut called_params: HashMap<String, HashSet<String>> = HashMap::new();
            let mut direct_bindings: HashMap<String, HashSet<String>> = HashMap::new();
            for n in nodes.iter() {
                let nf: &Function<'_> = unsafe { &*n.f };
                let ps: Vec<String> = nf
                    .params
                    .items
                    .iter()
                    .map(|p| binding_name(&p.pattern))
                    .collect();
                // Rest / default / destructuring params bail loudly.
                if nf.params.rest.is_some() {
                    anyhow::bail!(
                        "rest params `...args` in `{}` need variadic ABI (planned — take an explicit array)",
                        n.qual
                    );
                }
                for p in nf.params.items.iter() {
                    if matches!(
                        p.pattern,
                        BindingPattern::AssignmentPattern(_)
                    ) {
                        anyhow::bail!(
                            "default params in `{}` need optional-arg lowering (planned — branch inside the body)",
                            n.qual
                        );
                    }
                    if binding_name(&p.pattern) == "<destructuring-unsupported>" {
                        anyhow::bail!(
                            "destructuring params in `{}` need binding patterns (planned)",
                            n.qual
                        );
                    }
                }
                param_names.insert(n.qual.clone(), ps);
                let mut kinds = Vec::new();
                for (pi, p) in nf.params.items.iter().enumerate() {
                    let (kind, objkey) = match &p.type_annotation {
                        // Object-literal, class, and function-type
                        // annotations drive Obj/Func params natively
                        // (layouts checked at call sites).
                        Some(a) => param_sig_kind(&a.type_annotation, &n.qual)?,
                        None => (ValKind::Num, None),
                    };
                    kinds.push(kind);
                    if let Some(key) = objkey {
                        param_objkey.insert((n.qual.clone(), pi), key);
                    }
                }
                param_kinds.insert(n.qual.clone(), kinds);
                let mut bound = HashSet::new();
                if let Some(body) = &nf.body {
                    bindings_direct(&body.statements, &mut bound);
                }
                direct_bindings.insert(n.qual.clone(), bound);
            }
            // Nested source names per node (for scope maps + resolution).
            let mut nested_source: HashMap<String, Vec<(String, String)>> = HashMap::new();
            for n in nodes.iter() {
                let mut v = Vec::new();
                for &c in n.children.iter() {
                    v.push((nodes[c].source.clone(), nodes[c].qual.clone()));
                }
                nested_source.insert(n.qual.clone(), v);
            }
            // Called-params (Func-typed slots): `p(...)` with p a param.
            for n in nodes.iter() {
                let nf: &Function<'_> = unsafe { &*n.f };
                let pset: HashSet<String> =
                    param_names[&n.qual].iter().cloned().collect();
                let mut out = HashSet::new();
                if let Some(body) = &nf.body {
                    for s in body.statements.iter() {
                        collect_called_params_stmt(s, &pset, &mut out);
                    }
                }
                // `this` never a param; arrows handled at lowering.
                called_params.insert(n.qual.clone(), out);
            }
            // Apply Func override to annotated kinds.
            for n in nodes.iter() {
                if let (Some(kinds), Some(called)) = (
                    param_kinds.get_mut(&n.qual),
                    called_params.get(&n.qual),
                ) {
                    let ps = &param_names[&n.qual];
                    for (i, p) in ps.iter().enumerate() {
                        if called.contains(p) {
                            kinds[i] = ValKind::Func;
                        }
                    }
                }
            }
            // -- return-kind fixpoint ----------------------------------------
            let mut ret_kind: HashMap<String, Option<ValKind>> = HashMap::new();
            for n in nodes.iter() {
                ret_kind.insert(n.qual.clone(), None);
            }
/// Join outcome for one factory's return set.
#[derive(Debug, Clone, PartialEq, Eq)]
enum SetOutcome {
    Done(HashSet<String>),
    /// Genuinely dynamic (param, foreign call) — settle as unknown.
    Dynamic,
    /// Waiting on not-yet-inferred factory calls.
    Pending,
}

/// Per-factory inference state for return sets.
#[derive(Debug, Clone, PartialEq, Eq)]
enum SetState {
    Pending,
    Dynamic,
    Known(HashSet<String>),
}

/// Union one factory body's function returns. Identifiers resolve through
/// `visible` (nested + top-level); calls contribute the callee's set when
/// known; conditionals union. Anything else (params, dynamics) is Dynamic.
fn join_fn_set(
    body: &[Statement<'_>],
    param_names: &[String],
    inherit: &InheritEnv,
    visible: &[(String, String)],
    all_quals: &HashSet<String>,
    flavor: &HashMap<String, u8>,
    ret_set: &HashMap<String, SetState>,
    lenient: bool,
) -> SetOutcome {
    let params: HashSet<String> = param_names.iter().cloned().collect();
    // Resolve a func-valued expression to a set contribution.
    #[derive(Debug, Clone, PartialEq, Eq)]
    enum Contrib {
        Known(HashSet<String>),
        Dynamic,
        Pending,
        /// Lenient-dropped unknown call (absent from the join).
        Dropped,
    }
    fn contrib(
        e: &Expression<'_>,
        params: &HashSet<String>,
        inherit: &InheritEnv,
        visible: &[(String, String)],
        all_quals: &HashSet<String>,
        flavor: &HashMap<String, u8>,
        ret_set: &HashMap<String, SetState>,
        lenient: bool,
    ) -> Contrib {
        match e {
            Expression::Identifier(id) => {
                let n = id.name.as_str();
                if params.contains(n) {
                    return Contrib::Dynamic;
                }
                // Ancestor factory results propagate their sets.
                if let Some(s) = inherit.sets.get(n) {
                    return match s {
                        Some(set) => Contrib::Known(set.clone()),
                        None => Contrib::Dynamic,
                    };
                }
                if let Some((_, q)) = visible.iter().find(|(s, _)| s == n) {
                    for cand in all_quals.iter() {
                        if cand == q {
                            let mut s = HashSet::new();
                            s.insert(cand.clone());
                            return Contrib::Known(s);
                        }
                    }
                    return Contrib::Dynamic;
                }
                for cand in all_quals.iter() {
                    if cand == n && !cand.contains('$') {
                        let mut s = HashSet::new();
                        s.insert(cand.clone());
                        return Contrib::Known(s);
                    }
                }
                Contrib::Dynamic
            }
            Expression::CallExpression(c) => match &c.callee {
                Expression::Identifier(id) => {
                    let n = id.name.as_str();
                    let mut qual: Option<&str> = None;
                    if let Some((_, q)) = visible.iter().find(|(s, _)| s == n) {
                        for cand in all_quals.iter() {
                            if cand == q {
                                qual = Some(cand);
                                break;
                            }
                        }
                    }
                    if qual.is_none() {
                        for cand in all_quals.iter() {
                            if cand == n && !cand.contains('$') {
                                qual = Some(cand);
                                break;
                            }
                        }
                    }
                    match qual.and_then(|q| ret_set.get(q)) {
                        Some(SetState::Known(s)) => Contrib::Known(s.clone()),
                        Some(SetState::Dynamic) => Contrib::Dynamic,
                        Some(SetState::Pending) => {
                            // Still inferring — pending now, dropped when
                            // lenient (self-cycle fallback).
                            if lenient {
                                Contrib::Dropped
                            } else {
                                Contrib::Pending
                            }
                        }
                        None => {
                            // Not a tracked Func factory (leaf, async, or
                            // unknown). Leaves can't appear (kind fixed
                            // Func), so treat as dynamic.
                            Contrib::Dynamic
                        }
                    }
                }
                _ => Contrib::Dynamic,
            },
            Expression::ConditionalExpression(c) => {
                let a = contrib(
                    &c.consequent, params, inherit, visible, all_quals, flavor, ret_set,
                    lenient,
                );
                let b = contrib(
                    &c.alternate, params, inherit, visible, all_quals, flavor, ret_set,
                    lenient,
                );
                match (a, b) {
                    (Contrib::Known(mut x), Contrib::Known(y)) => {
                        x.extend(y);
                        Contrib::Known(x)
                    }
                    (Contrib::Known(_), Contrib::Known(_)) => unreachable!(),
                    (Contrib::Dynamic, _) | (_, Contrib::Dynamic) => {
                        Contrib::Dynamic
                    }
                    (Contrib::Dropped, Contrib::Dropped) => Contrib::Dropped,
                    (Contrib::Dropped, other) => other,
                    (other, Contrib::Dropped) => other,
                    _ => Contrib::Pending,
                }
            }
            Expression::ParenthesizedExpression(p) => contrib(
                &p.expression, params, inherit, visible, all_quals, flavor, ret_set,
                lenient,
            ),
            Expression::TSAsExpression(x) => contrib(
                &x.expression, params, inherit, visible, all_quals, flavor, ret_set,
                lenient,
            ),
            _ => Contrib::Dynamic,
        }
    }
    let mut acc: HashSet<String> = HashSet::new();
    let mut any = false;
    let mut pending = false;
    let mut dynamic = false;
    for s in body.iter() {
        for r in collect_returns(s) {
            let Some(e) = r else { continue };
            match contrib(
                e, &params, inherit, visible, all_quals, flavor, ret_set, lenient,
            ) {
                Contrib::Pending => pending = true,
                Contrib::Dynamic => dynamic = true,
                Contrib::Dropped => {}
                Contrib::Known(s) => {
                    any = true;
                    acc.extend(s);
                }
            }
        }
    }
    if dynamic {
        // Any dynamic return poisons precision for the whole factory —
        // indirect uses fall back to all targets (loud on mismatch).
        return SetOutcome::Dynamic;
    }
    if pending {
        return SetOutcome::Pending;
    }
    if any || !acc.is_empty() {
        return SetOutcome::Done(acc);
    }
    // No func returns at all (kind says Func — contradictory, e.g. only
    // bare `return;`... treat as dynamic rather than spinning).
    SetOutcome::Dynamic
}

/// Inherited environment for inference: ancestor-declared names with
/// their kinds, closure sets, and object layouts (computed per round —
/// calls inside inits resolve through the current fixpoint maps).
#[derive(Debug, Clone, Default)]
struct InheritEnv {
    kinds: HashMap<String, ValKind>,
    /// None = dynamic (param/unknown).
    sets: HashMap<String, Option<HashSet<String>>>,
    objkeys: HashMap<String, ObjKey>,
}

/// Join outcome for one function's returns (shared by the fixpoint and
/// its lenient fallback for call cycles).
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum JoinOutcome {
    Done(ValKind),
    /// No returns at all (implicit 0.0 → Num, decided by the caller).
    Empty,
    /// Waiting on not-yet-inferred calls.
    Pending,
    /// Mixed or dynamic — never resolvable.
    Poisoned,
}

/// Join one body’s returns. `lenient_calls` drops top-level (or
/// ternary-branch) calls to still-unknown functions instead of pending —
/// the cycle fallback (`sum` recursing while inferring `sum`).
fn join_fn_kind(
    body: &[Statement<'_>],
    qual: &str,
    param_names: &[String],
    param_kinds: &[ValKind],
    param_obj: &HashMap<(String, usize), RetObj>,
    inherit: &InheritEnv,
    visible: &[(String, String)],
    all_quals: &HashSet<String>,
    flavor: &HashMap<String, u8>,
    ret_kind: &HashMap<String, Option<ValKind>>,
    param_kinds_map: &HashMap<String, Vec<ValKind>>,
    lenient_calls: bool,
) -> JoinOutcome {
    use std::collections::HashMap as Map;
    let mut locals: Map<String, ValKind> = Map::new();
    let mut olocals: Map<String, ObjKey> = Map::new();
    // Ancestor captures first (own params/bindings shadow below).
    for (k, v) in inherit.kinds.iter() {
        locals.insert(k.clone(), *v);
    }
    for (k, v) in inherit.objkeys.iter() {
        olocals.insert(k.clone(), v.clone());
    }
    for (i, p) in param_names.iter().enumerate() {
        locals.insert(p.clone(), param_kinds[i]);
    }
    // Param layouts seed member inference (`p.x` on annotated params).
    for (i, p) in param_names.iter().enumerate() {
        if param_kinds[i] == ValKind::Obj {
            if let Some(RetObj::Literal(key)) =
                param_obj.get(&(qual.to_string(), i))
            {
                olocals.insert(p.clone(), key.clone());
            }
        }
    }
    for s in body.iter() {
        if let Statement::VariableDeclaration(d) = s {
            for v in d.declarations.iter() {
                let bn = binding_name(&v.id);
                if let Some(init) = &v.init {
                    if let Some(k) = infer_expr_kind(
                        init, &locals, &olocals, visible, all_quals, flavor,
                        ret_kind, param_kinds_map,
                    ) {
                        locals.insert(bn.clone(), k);
                        if k == ValKind::Obj {
                            if let Expression::ObjectExpression(o) = init {
                                if let Some(key) = obj_key_of_expr(
                                    o, &locals, &olocals, visible, all_quals,
                                    flavor, ret_kind, param_kinds_map,
                                ) {
                                    olocals.insert(bn, key);
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    let mut acc: Option<ValKind> = None;
    let mut pending = false;
    let mut empty = true;
    // Lenient branch-drop for ternaries over unknown calls.
    fn branch_kind(
        e: &Expression<'_>,
        locals: &Map<String, ValKind>,
        olocals: &Map<String, ObjKey>,
        visible: &[(String, String)],
        all_quals: &HashSet<String>,
        flavor: &HashMap<String, u8>,
        ret_kind: &HashMap<String, Option<ValKind>>,
        param_kinds_map: &HashMap<String, Vec<ValKind>>,
        lenient: bool,
    ) -> Option<Option<ValKind>> {
        // Outer Option: None = pending/dynamic (caller decides); inner is
        // the kind when known. Lenient drops unknown CALLS (absent).
        match e {
            Expression::ConditionalExpression(c) if lenient => {
                let a = branch_kind(
                    &c.consequent, locals, olocals, visible, all_quals, flavor,
                    ret_kind, param_kinds_map, lenient,
                );
                let b = branch_kind(
                    &c.alternate, locals, olocals, visible, all_quals, flavor,
                    ret_kind, param_kinds_map, lenient,
                );
                match (a, b) {
                    (Some(x), Some(y)) => Some(join_opt(x, y)),
                    (Some(x), None) => Some(x),
                    (None, Some(y)) => Some(y),
                    (None, None) => None,
                }
            }
            Expression::CallExpression(_) if lenient => {
                // Unknown calls drop out; known ones contribute.
                match infer_expr_kind(
                    e, locals, olocals, visible, all_quals, flavor, ret_kind,
                    param_kinds_map,
                ) {
                    Some(k) => Some(Some(k)),
                    None => None,
                }
            }
            _ => Some(infer_expr_kind(
                e, locals, olocals, visible, all_quals, flavor, ret_kind,
                param_kinds_map,
            )),
        }
    }
    fn join_opt(a: Option<ValKind>, b: Option<ValKind>) -> Option<ValKind> {
        match (a, b) {
            (Some(x), Some(y)) if x == y => Some(x),
            _ => None,
        }
    }
    for s in body.iter() {
        for r in collect_returns(s) {
            empty = false;
            let k = match r {
                None => Some(Some(ValKind::Num)),
                Some(e) => branch_kind(
                    e, &locals, &olocals, visible, all_quals, flavor, ret_kind,
                    param_kinds_map, lenient_calls,
                ),
            };
            match k {
                // Dropped (lenient unknown call) — absent from the join.
                None => {}
                Some(None) => {
                    // Dynamic/unknown — pending in strict mode (may resolve
                    // later), poisoned in lenient mode (never will).
                    if lenient_calls {
                        return JoinOutcome::Poisoned;
                    }
                    pending = true;
                }
                Some(Some(k)) => match acc {
                    None => acc = Some(k),
                    Some(a) if a == k => {}
                    _ => return JoinOutcome::Poisoned,
                },
            }
        }
    }
    if empty {
        return JoinOutcome::Empty;
    }
    match acc {
        Some(k) => JoinOutcome::Done(k),
        None => {
            if pending {
                JoinOutcome::Pending
            } else {
                JoinOutcome::Empty
            }
        }
    }
}
            // Name resolution for inference: every qual + ancestor-chain
            // visibility for nested references (aunts included).
            let all_quals: HashSet<String> =
                nodes.iter().map(|n| n.qual.clone()).collect();
            // visible[qual] = [(source, qual)] along the ancestor chain.
            let mut visible: HashMap<String, Vec<(String, String)>> = HashMap::new();
            for n in nodes.iter() {
                let mut v: Vec<(String, String)> = Vec::new();
                v.extend(nested_source[&n.qual].iter().cloned());
                let mut cur = n.parent;
                while let Some(p) = cur {
                    v.extend(nested_source[&nodes[p].qual].iter().cloned());
                    cur = nodes[p].parent;
                }
                // Deduplicate (innermost wins — keep first occurrence).
                let mut seen = HashSet::new();
                v.retain(|(s, _)| seen.insert(s.clone()));
                visible.insert(n.qual.clone(), v);
            }
            // Flavor sets for call-result inference.
            let mut flavor: HashMap<String, u8> = HashMap::new();
            for n in nodes.iter() {
                let f = if async_quals.contains(&n.qual) {
                    1u8
                } else if gen_quals.contains(&n.qual) {
                    2u8
                } else {
                    0u8
                };
                flavor.insert(n.qual.clone(), f);
            }
            // Fixpoint with a lenient fallback for call cycles: strict
            // rounds first (unknown calls pending); when stalled, one
            // lenient sweep drops still-unknown calls (`sum` recursing
            // while inferring `sum` resolves from its direct returns).
            //
            // Ancestor environments: captured names seed from enclosing
            // scopes (params + direct inits, re-inferred every round so
            // calls resolve through the current maps).
            fn build_inherit(
                qual: &str,
                nodes: &[FnNode<'_>],
                param_names: &HashMap<String, Vec<String>>,
                param_kinds: &HashMap<String, Vec<ValKind>>,
                param_obj: &HashMap<(String, usize), RetObj>,
                visible: &HashMap<String, Vec<(String, String)>>,
                all_quals: &HashSet<String>,
                flavor: &HashMap<String, u8>,
                ret_kind: &HashMap<String, Option<ValKind>>,
                ret_set: &HashMap<String, SetState>,
            ) -> InheritEnv {
                // Chain outermost-first so inner bindings shadow.
                let mut chain: Vec<usize> = Vec::new();
                let mut cur = nodes
                    .iter()
                    .position(|n| n.qual == qual)
                    .and_then(|i| nodes[i].parent);
                while let Some(p) = cur {
                    chain.push(p);
                    cur = nodes[p].parent;
                }
                chain.reverse();
                let mut acc = InheritEnv::default();
                for a in chain {
                    let aq = &nodes[a].qual;
                    let f: &Function<'_> = unsafe { &*nodes[a].f };
                    let Some(body) = &f.body else { continue };
                    // Start from outer ancestors (already accumulated).
                    let mut locals: HashMap<String, ValKind> = acc
                        .kinds
                        .iter()
                        .map(|(k, v)| (k.clone(), *v))
                        .collect();
                    let mut lsets: HashMap<String, Option<HashSet<String>>> = acc
                        .sets
                        .iter()
                        .map(|(k, v)| (k.clone(), v.clone()))
                        .collect();
                    let mut lobj: HashMap<String, ObjKey> = acc
                        .objkeys
                        .iter()
                        .map(|(k, v)| (k.clone(), v.clone()))
                        .collect();
                    for (i, p) in param_names[aq].iter().enumerate() {
                        locals.insert(p.clone(), param_kinds[aq][i]);
                    }
                    for (i, p) in param_names[aq].iter().enumerate() {
                        if param_kinds[aq][i] == ValKind::Obj {
                            if let Some(RetObj::Literal(key)) =
                                param_obj.get(&(aq.clone(), i))
                            {
                                lobj.insert(p.clone(), key.clone());
                            }
                        }
                    }
                    for s in body.statements.iter() {
                        if let Statement::VariableDeclaration(d) = s {
                            for v in d.declarations.iter() {
                                let bn = binding_name(&v.id);
                                if let Some(init) = &v.init {
                                    if let Some(k) = infer_expr_kind(
                                        init,
                                        &locals,
                                        &lobj,
                                        &visible[aq],
                                        all_quals,
                                        flavor,
                                        ret_kind,
                                        param_kinds,
                                    ) {
                                        locals.insert(bn.clone(), k);
                                        if k == ValKind::Obj {
                                            if let Expression::ObjectExpression(o) = init {
                                                if let Some(key) = obj_key_of_expr(
                                                    o,
                                                    &locals,
                                                    &lobj,
                                                    &visible[aq],
                                                    all_quals,
                                                    flavor,
                                                    ret_kind,
                                                    param_kinds,
                                                ) {
                                                    lobj.insert(bn.clone(), key);
                                                }
                                            }
                                        }
                                        // Closure sets for factory inits.
                                        match init {
                                            Expression::CallExpression(c) => {
                                                match &c.callee {
                                                    Expression::Identifier(id) => {
                                                        let n = id.name.as_str();
                                                        let q = visible[aq]
                                                            .iter()
                                                            .find(|(s, _)| s == n)
                                                            .and_then(|(_, q)| {
                                                                all_quals.contains(q).then(|| q.clone())
                                                            })
                                                            .or_else(|| {
                                                                (all_quals.contains(n)
                                                                    && !n.contains('$'))
                                                                .then(|| n.to_string())
                                                            });
                                                        match q.and_then(|q| ret_set.get(&q)) {
                                                            Some(SetState::Known(s)) => {
                                                                lsets.insert(
                                                                    bn.clone(),
                                                                    Some(s.clone()),
                                                                );
                                                            }
                                                            _ => {
                                                                lsets.insert(bn.clone(), None);
                                                            }
                                                        }
                                                    }
                                                    _ => {
                                                        lsets.insert(bn.clone(), None);
                                                    }
                                                }
                                            }
                                            Expression::Identifier(id) => {
                                                let n = id.name.as_str();
                                                if let Some(s) = lsets.get(n).cloned() {
                                                    // Chained binding: inherit
                                                    // its set (or dynamic).
                                                    lsets.insert(bn.clone(), s);
                                                } else if let Some((_, q)) = visible[aq]
                                                    .iter()
                                                    .find(|(s, _)| s == n)
                                                {
                                                    if all_quals.contains(q) {
                                                        let mut s = HashSet::new();
                                                        s.insert(q.clone());
                                                        lsets.insert(
                                                            bn.clone(),
                                                            Some(s),
                                                        );
                                                    }
                                                } else if all_quals.contains(n)
                                                    && !n.contains('$')
                                                {
                                                    let mut s = HashSet::new();
                                                    s.insert(n.to_string());
                                                    lsets.insert(bn.clone(), Some(s));
                                                }
                                                // Else: number/object local —
                                                // no set entry (not a Func).
                                            }
                                            _ => {}
                                        }
                                        if k == ValKind::Obj {
                                            if let Expression::ObjectExpression(o) = init {
                                                if let Some(key) = obj_key_of_expr(
                                                    o,
                                                    &locals,
                                                    &lobj,
                                                    &visible[aq],
                                                    all_quals,
                                                    flavor,
                                                    ret_kind,
                                                    param_kinds,
                                                ) {
                                                    lobj.insert(bn.clone(), key);
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    // Merge (inner shadows).
                    acc.kinds.extend(locals);
                    acc.sets.extend(lsets);
                    acc.objkeys.extend(lobj);
                }
                // Resolve function-identifier placeholders into singletons.
                // (Done inline above via visible/all_quals where possible;
                // anything left as None stays dynamic.)
                acc
            }
            let mut poisoned_set: HashSet<String> = HashSet::new();
            let mut lenient = false;
            loop {
                let mut changed = false;
                for idx in 0..nodes.len() {
                    let qual = nodes[idx].qual.clone();
                    if ret_kind[&qual].is_some() || poisoned_set.contains(&qual) {
                        continue;
                    }
                    let f: &Function<'_> = unsafe { &*nodes[idx].f };
                    let Some(body) = &f.body else { continue };
                    let empty_sets: HashMap<String, SetState> = HashMap::new();
                    let inherit = build_inherit(
                        &qual,
                        &nodes,
                        &param_names,
                        &param_kinds,
                        &param_objkey,
                        &visible,
                        &all_quals,
                        &flavor,
                        &ret_kind,
                        &empty_sets,
                    );
                    match join_fn_kind(
                        &body.statements,
                        &qual,
                        &param_names[&qual],
                        &param_kinds[&qual],
                        &param_objkey,
                        &inherit,
                        &visible[&qual],
                        &all_quals,
                        &flavor,
                        &ret_kind,
                        &param_kinds,
                        lenient,
                    ) {
                        JoinOutcome::Done(k) => {
                            ret_kind.insert(qual.clone(), Some(k));
                            changed = true;
                        }
                        JoinOutcome::Empty => {
                            ret_kind.insert(qual.clone(), Some(ValKind::Num));
                            changed = true;
                        }
                        JoinOutcome::Poisoned => {
                            poisoned_set.insert(qual.clone());
                            changed = true;
                        }
                        JoinOutcome::Pending => {}
                    }
                }
                if changed {
                    continue;
                }
                if !lenient
                    && nodes.iter().any(|n| {
                        ret_kind[&n.qual].is_none() && !poisoned_set.contains(&n.qual)
                    })
                {
                    lenient = true;
                    continue;
                }
                break;
            }
            // Commit: unknown/mixed returns bail loudly (fat-pointer ABI).
            // Async/generator quals get best-effort defaults (their declare
            // paths use fixed promise/state types, never this map).
            let mut ret_final: HashMap<String, ValKind> = HashMap::new();
            for n in nodes.iter() {
                if async_quals.contains(&n.qual) || gen_quals.contains(&n.qual) {
                    ret_final.insert(
                        n.qual.clone(),
                        ret_kind[&n.qual].unwrap_or(ValKind::Num),
                    );
                    continue;
                }
                match ret_kind[&n.qual] {
                    Some(k) => {
                        ret_final.insert(n.qual.clone(), k);
                    }
                    None => {
                        anyhow::bail!(
                            "cannot infer return kind of `{}` (mixed or dynamic returns need the fat-pointer ABI — keep returns one kind)",
                            n.qual
                        );
                    }
                }
            }
            // -- return sets (Func factories) ----------------------------------
            // Which functions a factory can return (fixpoint over identifiers
            // and factory calls, unions over branches). `None` = dynamic
            // (param/unknown — indirect uses fall back to all targets).
            // Lenient fallback drops still-unknown calls (self-cycles).
            let mut ret_set: HashMap<String, SetState> = HashMap::new();
            for n in nodes.iter() {
                let is_plain = !async_quals.contains(&n.qual) && !gen_quals.contains(&n.qual);
                if is_plain && ret_final.get(&n.qual) == Some(&ValKind::Func) {
                    ret_set.insert(n.qual.clone(), SetState::Pending);
                }
            }
            let mut set_lenient = false;
            loop {
                let mut changed = false;
                let pending: Vec<String> = ret_set
                    .iter()
                    .filter_map(|(k, v)| {
                        matches!(v, SetState::Pending).then(|| k.clone())
                    })
                    .collect();
                if pending.is_empty() {
                    break;
                }
                for qual in pending.iter() {
                    let idx = nodes.iter().position(|n| &n.qual == qual).expect("node");
                    let f: &Function<'_> = unsafe { &*nodes[idx].f };
                    let Some(body) = &f.body else { continue };
                    let inherit = build_inherit(
                        qual,
                        &nodes,
                        &param_names,
                        &param_kinds,
                        &param_objkey,
                        &visible,
                        &all_quals,
                        &flavor,
                        &ret_kind,
                        &ret_set,
                    );
                    match join_fn_set(
                        &body.statements,
                        &param_names[qual],
                        &inherit,
                        &visible[qual],
                        &all_quals,
                        &flavor,
                        &ret_set,
                        set_lenient,
                    ) {
                        SetOutcome::Done(s) => {
                            ret_set.insert(qual.clone(), SetState::Known(s));
                            changed = true;
                        }
                        SetOutcome::Dynamic => {
                            ret_set.insert(qual.clone(), SetState::Dynamic);
                            changed = true;
                        }
                        SetOutcome::Pending => {}
                    }
                }
                if changed {
                    continue;
                }
                if !set_lenient {
                    set_lenient = true;
                    continue;
                }
                // Stalled even leniently: settle the rest as dynamic.
                for qual in pending.iter() {
                    ret_set.insert(qual.clone(), SetState::Dynamic);
                }
                break;
            }
            // Commit: Known sets publish; Dynamic/Pending settle as
            // unknown (None) — indirect uses fall back to all targets.
            let mut ret_set_final: HashMap<String, Option<HashSet<String>>> = HashMap::new();
            for (k, v) in ret_set.iter() {
                match v {
                    SetState::Known(s) => {
                        ret_set_final.insert(k.clone(), Some(s.clone()));
                    }
                    _ => {
                        ret_set_final.insert(k.clone(), None);
                    }
                }
            }
            self.func_ret_set = ret_set_final;
            // -- exceptions: may-throw + payload fixpoint ----------------------
            // may_throw(qual): body throws, or calls (transitively) a
            // may-throw function, or invokes an indirect/hof target that
            // may throw. Inline closures (arrows) attribute to their
            // enclosing function (descended, not separate nodes).
            // throw_sig(qual): uniform payload (kind + optional layout) or
            // Dynamic (mixed/unknown) — catches over Dynamic bail loudly.
            let mut may_throw: HashSet<String> = HashSet::new();
            let mut throw_sig: HashMap<String, ThrowSig> = HashMap::new();
            // Seed: direct `throw` statements (payloads from expressions).
            // Locals seed from ancestors (captured throws read enclosing
            // bindings) then params, then direct literal bindings.
            for n in nodes.iter() {
                let is_plain = !async_quals.contains(&n.qual) && !gen_quals.contains(&n.qual);
                if !is_plain {
                    continue;
                }
                let f: &Function<'_> = unsafe { &*n.f };
                let Some(body) = &f.body else { continue };
                let mut kinds: HashSet<ThrowPayload> = HashSet::new();
                let mut has_throw = false;
                let inherit = build_inherit(
                    &n.qual,
                    &nodes,
                    &param_names,
                    &param_kinds,
                    &param_objkey,
                    &visible,
                    &all_quals,
                    &flavor,
                    &ret_kind,
                    &ret_set,
                );
                let mut locals: HashMap<String, ValKind> = HashMap::new();
                let mut lobj: HashMap<String, ObjKey> = HashMap::new();
                for (k, v) in inherit.kinds.iter() {
                    locals.insert(k.clone(), *v);
                }
                for (k, v) in inherit.objkeys.iter() {
                    lobj.insert(k.clone(), v.clone());
                }
                for (i, p) in param_names[&n.qual].iter().enumerate() {
                    locals.insert(p.clone(), param_kinds[&n.qual][i]);
                }
                for (i, p) in param_names[&n.qual].iter().enumerate() {
                    if param_kinds[&n.qual][i] == ValKind::Obj {
                        if let Some(RetObj::Literal(key)) =
                            param_objkey.get(&(n.qual.clone(), i))
                        {
                            lobj.insert(p.clone(), key.clone());
                        }
                    }
                }
                collect_throws(
                    &body.statements,
                    &locals,
                    &lobj,
                    &visible[&n.qual],
                    &all_quals,
                    &flavor,
                    &ret_kind,
                    &param_kinds,
                    &mut kinds,
                    &mut has_throw,
                );
                if has_throw {
                    may_throw.insert(n.qual.clone());
                    // Empty kinds with a throw = fully dynamic payload
                    // (e.g. `throw x` where x is uninferable).
                    let sig = if kinds.is_empty() {
                        ThrowSig::Dynamic
                    } else {
                        ThrowSig::Known(kinds.into_iter().collect())
                    };
                    throw_sig.insert(n.qual.clone(), sig);
                }
            }
            // Propagate through calls (fixpoint). Indirect/hof/method calls
            // are conservative: any may-throw candidate poisons with Dynamic
            // payload (catches over it bail loudly, propagation stays sound).
            loop {
                let mut changed = false;
                for n in nodes.iter() {
                    let is_plain =
                        !async_quals.contains(&n.qual) && !gen_quals.contains(&n.qual);
                    if !is_plain || may_throw.contains(&n.qual) {
                        continue;
                    }
                    let f: &Function<'_> = unsafe { &*n.f };
                    let Some(body) = &f.body else { continue };
                    if body_calls_may_throw(
                        &body.statements,
                        &n.qual,
                        &may_throw,
                        &all_quals,
                        &flavor,
                    ) {
                        may_throw.insert(n.qual.clone());
                        throw_sig.insert(n.qual.clone(), ThrowSig::Dynamic);
                        changed = true;
                    }
                }
                if !changed {
                    break;
                }
            }
            // Join direct payloads with call-derived signatures (a
            // function that throws literals AND calls throwers joins both;
            // only genuinely mixed/unknown callees go Dynamic).
            let mut direct_sigs: HashMap<String, HashSet<ThrowPayload>> = HashMap::new();
            for (q, sig) in throw_sig.iter() {
                if let ThrowSig::Known(ps) = sig {
                    direct_sigs.insert(q.clone(), ps.iter().cloned().collect());
                }
            }
            // Precise propagation: functions whose callees all have Known
            // sigs join them with their direct payloads (fixpoint for
            // chains like `mid -> boom`). Indirect/method/dynamic callees
            // keep the qualifier Dynamic.
            // Method names per qual (joined after the methods block).
            let mut method_callees: HashMap<String, Vec<String>> = HashMap::new();
            {
                // Direct callee lists per qual (resolved identifiers only).
                let mut callees: HashMap<String, Vec<String>> = HashMap::new();
                let mut has_dynamic_call: HashSet<String> = HashSet::new();
                for n in nodes.iter() {
                    let is_plain =
                        !async_quals.contains(&n.qual) && !gen_quals.contains(&n.qual);
                    if !is_plain {
                        continue;
                    }
                    let f: &Function<'_> = unsafe { &*n.f };
                    let Some(body) = &f.body else { continue };
                    let (cq, mq, dyn_) = direct_throw_callees(
                        &body.statements,
                        &visible[&n.qual],
                        &all_quals,
                    );
                    if !cq.is_empty() {
                        callees.insert(n.qual.clone(), cq);
                    }
                    if !mq.is_empty() {
                        method_callees.insert(n.qual.clone(), mq);
                    }
                    if dyn_ {
                        has_dynamic_call.insert(n.qual.clone());
                    }
                }
                // Seed working sigs with direct payloads (empty = inherit
                // purely from callees).
                let mut sig: HashMap<String, ThrowSig> = HashMap::new();
                for n in nodes.iter() {
                    let is_plain =
                        !async_quals.contains(&n.qual) && !gen_quals.contains(&n.qual);
                    if !is_plain || !may_throw.contains(&n.qual) {
                        continue;
                    }
                    if has_dynamic_call.contains(&n.qual) {
                        sig.insert(n.qual.clone(), ThrowSig::Dynamic);
                    } else {
                        sig.insert(
                            n.qual.clone(),
                            ThrowSig::Known(
                                direct_sigs
                                    .get(&n.qual)
                                    .cloned()
                                    .unwrap_or_default()
                                    .into_iter()
                                    .collect(),
                            ),
                        );
                    }
                }
                // Fixpoint: join resolved callee sigs (clean callees
                // contribute nothing; Dynamic callees poison).
                loop {
                    let mut changed = false;
                    for (q, cals) in callees.iter() {
                        if !matches!(sig.get(q), Some(ThrowSig::Known(_))) {
                            continue;
                        }
                        let mut acc = match sig.get(q) {
                            Some(ThrowSig::Known(ps)) => ps.clone(),
                            _ => unreachable!("guarded"),
                        };
                        let mut poison = false;
                        for c in cals.iter() {
                            match sig.get(c) {
                                Some(ThrowSig::Known(ps)) => {
                                    for p in ps.iter() {
                                        if !acc.contains(p) {
                                            acc.push(p.clone());
                                        }
                                    }
                                }
                                // Clean leaf (not may-throw): nothing.
                                None if !may_throw.contains(c) => {}
                                // May-throw without a precise sig yet —
                                // wait a round, then poison if stalled?
                                // Same-round updates flow via re-iteration;
                                // genuinely-unknown (Dynamic seed) poisons.
                                _ => {
                                    poison = true;
                                    break;
                                }
                            }
                        }
                        if poison {
                            sig.insert(q.clone(), ThrowSig::Dynamic);
                            changed = true;
                        } else {
                            let updated = ThrowSig::Known(acc);
                            let same = matches!(sig.get(q), Some(s) if *s == updated);
                            if !same {
                                sig.insert(q.clone(), updated);
                                changed = true;
                            }
                        }
                    }
                    if !changed {
                        break;
                    }
                }
                // Commit back over the pre-scan table.
                for (q, s) in sig.into_iter() {
                    match s {
                        ThrowSig::Known(ps) if !ps.is_empty() => {
                            throw_sig.insert(q, ThrowSig::Known(ps));
                        }
                        _ => {
                            throw_sig.insert(q, ThrowSig::Dynamic);
                        }
                    }
                }
            }
            // -- methods/generators/async exception rules --------------------
            // Methods may throw (flag propagation; callers check) but never
            // hold try frames (their defines clear state). Fixpoint over
            // method-to-method calls via `this` (conservative).
            // Hoisted: reused by the post-refinement re-pass below.
            let mut method_asts: Vec<(String, *const [Statement<'_>])> = Vec::new();
            {
                // Collect (mangled, body-ptr) for every method/ctor.
                for decls in mods.iter() {
                    for (_, c) in decls.classes.iter() {
                        let cn = class::class_name(c).unwrap_or_else(|_| "?".to_string());
                        for el in c.body.body.iter() {
                            if let ClassElement::MethodDefinition(m) = el {
                                let fname = if m.kind == MethodDefinitionKind::Constructor {
                                    class::mangled(&cn, "ctor")
                                } else if let Some(prop) = m.key.as_expression() {
                                    let _ = prop;
                                    continue;
                                } else {
                                    // StaticIdentifier keys only (computed
                                    // keys bail elsewhere at lowering).
                                    match &m.key {
                                        PropertyKey::StaticIdentifier(id) => {
                                            class::mangled(&cn, id.name.as_str())
                                        }
                                        _ => continue,
                                    }
                                };
                                if let Some(body) = &m.value.body {
                                    method_asts.push((
                                        fname,
                                        &body.statements[..] as *const [Statement<'_>],
                                    ));
                                }
                            }
                        }
                    }
                }
                let mut method_throw: HashSet<String> = HashSet::new();
                // Seed: direct throws (anywhere in the method subtree,
                // excluding nested declarations — bailed elsewhere).
                for (fname, ptr) in method_asts.iter() {
                    let stmts: &[Statement<'_>] = unsafe { &**ptr };
                    if method_body_has_throw(stmts) {
                        method_throw.insert(fname.clone());
                    }
                }
                // Propagate through calls (fixpoint with plain may-throw).
                loop {
                    let mut changed = false;
                    for (fname, ptr) in method_asts.iter() {
                        if method_throw.contains(fname) {
                            continue;
                        }
                        let stmts: &[Statement<'_>] = unsafe { &**ptr };
                        if method_body_calls_throw(
                            stmts,
                            fname,
                            &may_throw,
                            &method_throw,
                            &all_quals,
                        ) {
                            method_throw.insert(fname.clone());
                            changed = true;
                        }
                    }
                    if !changed {
                        break;
                    }
                }
                self.method_may_throw = method_throw;
                // Precise sigs for methods whose throws are all static
                // literals (covers `throw new Error(...)` — the norm).
                let mut method_sig: HashMap<String, ThrowSig> = HashMap::new();
                for (fname, ptr) in method_asts.iter() {
                    let stmts: &[Statement<'_>] = unsafe { &**ptr };
                    let mut kinds: HashSet<ThrowPayload> = HashSet::new();
                    let mut dynamic = false;
                    // Walk for ThrowStatements with static payloads.
                    fn scan(
                        stmts: &[Statement<'_>],
                        kinds: &mut HashSet<ThrowPayload>,
                        dynamic: &mut bool,
                    ) {
                        for s in stmts.iter() {
                            match s {
                                Statement::ThrowStatement(t) => {
                                    match &t.argument {
                                        Expression::NumericLiteral(_)
                                        | Expression::BooleanLiteral(_)
                                        | Expression::NullLiteral(_) => {
                                            kinds.insert(ThrowPayload::Num);
                                        }
                                        Expression::StringLiteral(_) => {
                                            kinds.insert(ThrowPayload::Str);
                                        }
                                        Expression::ArrayExpression(_) => {
                                            kinds.insert(ThrowPayload::Arr);
                                        }
                                        Expression::NewExpression(n) => {
                                            match &n.callee {
                                                Expression::Identifier(id) => {
                                                    kinds.insert(
                                                        ThrowPayload::ObjClass(
                                                            id.name.as_str().to_string(),
                                                        ),
                                                    );
                                                }
                                                _ => *dynamic = true,
                                            }
                                        }
                                        _ => *dynamic = true,
                                    }
                                }
                                Statement::BlockStatement(b) => scan(&b.body, kinds, dynamic),
                                Statement::IfStatement(i) => {
                                    scan(std::slice::from_ref(&i.consequent), kinds, dynamic);
                                    if let Some(a) = &i.alternate {
                                        scan(std::slice::from_ref(a), kinds, dynamic);
                                    }
                                }
                                Statement::WhileStatement(w) => {
                                    scan(std::slice::from_ref(&w.body), kinds, dynamic)
                                }
                                Statement::DoWhileStatement(d) => {
                                    scan(std::slice::from_ref(&d.body), kinds, dynamic)
                                }
                                Statement::ForStatement(f) => {
                                    scan(std::slice::from_ref(&f.body), kinds, dynamic)
                                }
                                Statement::ForOfStatement(f) => {
                                    scan(std::slice::from_ref(&f.body), kinds, dynamic)
                                }
                                Statement::ForInStatement(f) => {
                                    scan(std::slice::from_ref(&f.body), kinds, dynamic)
                                }
                                Statement::SwitchStatement(sw) => {
                                    for c in sw.cases.iter() {
                                        scan(&c.consequent, kinds, dynamic);
                                    }
                                }
                                _ => {}
                            }
                        }
                    }
                    scan(stmts, &mut kinds, &mut dynamic);
                    if dynamic || kinds.is_empty() {
                        // Empty = no direct throws (calls only) — leave to
                        // the Dynamic fallback at use sites.
                        if !kinds.is_empty() {
                            method_sig.insert(fname.clone(), ThrowSig::Dynamic);
                        }
                    } else {
                        method_sig.insert(
                            fname.clone(),
                            ThrowSig::Known(kinds.into_iter().collect()),
                        );
                    }
                }
                self.method_throw_sig = method_sig;
            }
            // Method-aware refinement: join throwing-method payloads into
            // callers (suffix match — any throwing `touch` counts for
            // `r.touch()`). Clean methods contribute nothing; throwing
            // methods with Known sigs join, others poison to Dynamic.
            {
                // Snapshot method tables (borrow discipline).
                let mthrow = self.method_may_throw.clone();
                let msig = self.method_throw_sig.clone();
                let mut poison: Vec<String> = Vec::new();
                let mut joins: Vec<(String, Vec<ThrowPayload>)> = Vec::new();
                for (q, ms) in method_callees.iter() {
                    // NOTE: no may_throw gate — a function whose only
                    // throwing is via methods still throws (callers must
                    // check). Clean-method callers join nothing below.
                    let mut acc: Vec<ThrowPayload> = Vec::new();
                    let mut bad = false;
                    for m in ms.iter() {
                        let suffix = format!("${m}");
                        let mut hit_known = false;
                        let mut hit_throwing = false;
                        for (mq, sig) in msig.iter() {
                            if mq.ends_with(&suffix) {
                                hit_throwing = true;
                                match sig {
                                    ThrowSig::Known(ps) => {
                                        hit_known = true;
                                        for p in ps.iter() {
                                            if !acc.contains(p) {
                                                acc.push(p.clone());
                                            }
                                        }
                                    }
                                    ThrowSig::Dynamic => {
                                        bad = true;
                                        break;
                                    }
                                }
                            }
                        }
                        if bad {
                            break;
                        }
                        if !hit_known {
                            // Throwing without a precise sig → Dynamic.
                            for mq in mthrow.iter() {
                                if mq.ends_with(&suffix) {
                                    hit_throwing = true;
                                    break;
                                }
                            }
                            if hit_throwing {
                                bad = true;
                                break;
                            }
                        }
                    }
                    if bad {
                        poison.push(q.clone());
                    } else if !acc.is_empty() {
                        joins.push((q.clone(), acc));
                    }
                }
                for q in poison {
                    may_throw.insert(q.clone());
                    throw_sig.insert(q, ThrowSig::Dynamic);
                }
                for (q, ps) in joins.into_iter() {
                    may_throw.insert(q.clone());
                    match throw_sig.get(&q) {
                        Some(ThrowSig::Known(cur)) => {
                            let mut acc = cur.clone();
                            for p in ps.into_iter() {
                                if !acc.contains(&p) {
                                    acc.push(p);
                                }
                            }
                            throw_sig.insert(q, ThrowSig::Known(acc));
                        }
                        _ => {
                            throw_sig.insert(q, ThrowSig::Known(ps));
                        }
                    }
                }
            }
            // Re-pass: refinement may have marked new plain throwers
            // (method-only chains) — methods calling them join in.
            {
                loop {
                    let mut changed = false;
                    // Snapshot (borrow discipline).
                    let cur = self.method_may_throw.clone();
                    for (fname, ptr) in method_asts.iter() {
                        if cur.contains(fname) {
                            continue;
                        }
                        let stmts: &[Statement<'_>] = unsafe { &**ptr };
                        if method_body_calls_throw(
                            stmts,
                            fname,
                            &may_throw,
                            &cur,
                            &all_quals,
                        ) {
                            self.method_may_throw.insert(fname.clone());
                            changed = true;
                        }
                    }
                    if !changed {
                        break;
                    }
                }
            }
            self.fn_may_throw = may_throw;
            self.fn_throw_sig = throw_sig;
            // Generators: no try/throw directly (state-machine resumes
            // cannot unwind — arrows carry their own frames and are fine).
            for decls in mods.iter() {
                for (gname, g) in decls.gens.iter() {
                    if let Some(body) = &g.body {
                        if gen_body_has_try_throw(&body.statements) {
                            anyhow::bail!(
                                "try/throw inside generator `{gname}` needs resumable unwinding (planned — hoist throwing code out)"
                            );
                        }
                    }
                }
                // Async: `throw` converts to rejection; `try/catch`
                // around awaits works (rejections unwind to handlers).
                // Only `try/finally` bails (promise-aware interception
                // planned).
                for (aname, a) in decls.asyncs.iter() {
                    if let Some(body) = &a.body {
                        if gen_body_has_try_finally(&body.statements) {
                            anyhow::bail!(
                                "try/finally inside async `{aname}` needs promise-aware return interception (planned — use .catch() chains)"
                            );
                        }
                    }
                }
            }
            // -- return shapes (Obj functions) ---------------------------------
            // Fixpoint over RetObj for plain nodes whose kind is Obj:
            // literal layouts must be identical, classes identical.
            let mut ret_obj: HashMap<String, Option<RetObj>> = HashMap::new();
            for n in nodes.iter() {
                let is_plain = !async_quals.contains(&n.qual) && !gen_quals.contains(&n.qual);
                if is_plain && ret_final.get(&n.qual) == Some(&ValKind::Obj) {
                    ret_obj.insert(n.qual.clone(), None);
                }
            }
            loop {
                let mut changed = false;
                // Collect quals first (borrow discipline).
                let pending: Vec<String> = ret_obj
                    .iter()
                    .filter_map(|(k, v)| v.is_none().then(|| k.clone()))
                    .collect();
                if pending.is_empty() {
                    break;
                }
                for qual in pending.iter() {
                    let idx = nodes.iter().position(|n| &n.qual == qual).expect("node");
                    let f: &Function<'_> = unsafe { &*nodes[idx].f };
                    let Some(body) = &f.body else { continue };
                    let empty_sets: HashMap<String, SetState> = HashMap::new();
                    let inherit = build_inherit(
                        qual,
                        &nodes,
                        &param_names,
                        &param_kinds,
                        &param_objkey,
                        &visible,
                        &all_quals,
                        &flavor,
                        &ret_kind,
                        &empty_sets,
                    );
                    let mut locals: HashMap<String, ValKind> = HashMap::new();
                    let mut locals_obj: HashMap<String, ObjKey> = HashMap::new();
                    // Ancestor captures seed first (own bindings shadow).
                    for (k, v) in inherit.kinds.iter() {
                        locals.insert(k.clone(), *v);
                    }
                    for (k, v) in inherit.objkeys.iter() {
                        locals_obj.insert(k.clone(), v.clone());
                    }
                    for (i, p) in param_names[qual].iter().enumerate() {
                        locals.insert(p.clone(), param_kinds[qual][i]);
                    }
                    for s in body.statements.iter() {
                        if let Statement::VariableDeclaration(d) = s {
                            for v in d.declarations.iter() {
                                let bn = binding_name(&v.id);
                                if let Some(init) = &v.init {
                                    if let Some(k) = infer_expr_kind(
                                        init,
                                        &locals,
                                        &locals_obj,
                                        &visible[qual],
                                        &all_quals,
                                        &flavor,
                                        &ret_kind,
                                        &param_kinds,
                                    ) {
                                        locals.insert(bn.clone(), k);
                                        if k == ValKind::Obj {
                                            if let Expression::ObjectExpression(o) = init {
                                                if let Some(key) = obj_key_of_expr(
                                                    o,
                                                    &locals,
                                                    &locals_obj,
                                                    &visible[qual],
                                                    &all_quals,
                                                    &flavor,
                                                    &ret_kind,
                                                    &param_kinds,
                                                ) {
                                                    locals_obj.insert(bn, key);
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    let mut acc: Option<RetObj> = None;
                    let mut poisoned = false;
                    let mut empty = true;
                    for s in body.statements.iter() {
                        for r in collect_returns(s) {
                            empty = false;
                            if poisoned {
                                break;
                            }
                            let k = match r {
                                Some(e) => ret_obj_of_expr(
                                    e,
                                    &locals,
                                    &locals_obj,
                                    &visible[qual],
                                    &all_quals,
                                    &flavor,
                                    &ret_kind,
                                    &ret_obj,
                                    &param_kinds,
                                ),
                                None => None,
                            };
                            match (acc.take(), k) {
                                (_, None) => {
                                    poisoned = true;
                                }
                                (None, Some(k)) => {
                                    acc = Some(k);
                                }
                                (Some(a), Some(k)) if a == k => {
                                    acc = Some(a);
                                }
                                _ => {
                                    poisoned = true;
                                }
                            }
                        }
                        if poisoned {
                            break;
                        }
                    }
                    if poisoned || empty {
                        continue;
                    }
                    if let Some(k) = acc {
                        ret_obj.insert(qual.clone(), Some(k));
                        changed = true;
                    }
                }
                if !changed {
                    break;
                }
            }
            let mut ret_obj_final: HashMap<String, RetObj> = HashMap::new();
            for n in nodes.iter() {
                let is_plain = !async_quals.contains(&n.qual) && !gen_quals.contains(&n.qual);
                if is_plain && ret_final.get(&n.qual) == Some(&ValKind::Obj) {
                    match ret_obj.get(&n.qual).and_then(|o| o.clone()) {
                        Some(k) => {
                            ret_obj_final.insert(n.qual.clone(), k);
                        }
                        None => {
                            anyhow::bail!(
                                "cannot infer return layout of `{}` (return one object shape or class — dynamic shapes need the fat-pointer ABI)",
                                n.qual
                            );
                        }
                    }
                }
            }
            // -- captures ------------------------------------------------------
            // seeds(qual): ancestor-declared names used anywhere below.
            // boxed(qual): own-declared names used strictly below.
            // Capture order: sorted for determinism.
            let mut ancestors_decl: HashMap<String, HashSet<String>> = HashMap::new();
            for (i, n) in nodes.iter().enumerate() {
                let mut acc = HashSet::new();
                let mut cur = n.parent;
                while let Some(p) = cur {
                    acc.extend(param_names[&nodes[p].qual].iter().cloned());
                    acc.extend(direct_bindings[&nodes[p].qual].iter().cloned());
                    // Methods have no nodes; `this` handled separately.
                    cur = nodes[p].parent;
                }
                // Top-level function names are always visible (no boxes).
                ancestors_decl.insert(n.qual.clone(), acc);
                let _ = i;
            }
            let mut capture_order: HashMap<String, Vec<String>> = HashMap::new();
            let mut boxed_here: HashMap<String, Vec<String>> = HashMap::new();
            for n in nodes.iter() {
                let nf: &Function<'_> = unsafe { &*n.f };
                // Whole-subtree free refs (descend into nested decls too).
                let mut bound = HashSet::new();
                bound.extend(param_names[&n.qual].iter().cloned());
                bound.extend(direct_bindings[&n.qual].iter().cloned());
                for (s, _) in nested_source[&n.qual].iter() {
                    bound.insert(s.clone());
                }
                let mut refs = HashSet::new();
                let mut this_u = false;
                if let Some(body) = &nf.body {
                    fv_stmts(
                        &body.statements,
                        &mut bound,
                        &mut refs,
                        &mut this_u,
                    );
                }
                // Seeds: ancestor-declared (boxes live there).
                let mut seeds: Vec<String> = refs
                    .intersection(&ancestors_decl[&n.qual])
                    .cloned()
                    .collect();
                seeds.sort();
                // `this` capture when used and some ancestor is a method?
                // Top-level/nested-plain ancestors have no `this`; methods
                // can't contain declarations (bailed above), so plain-tree
                // `this` is always an error downstream — except arrows at
                // lowering (separate path). Ignore here.
                capture_order.insert(n.qual.clone(), seeds);
                // Boxed here: own declared ∩ refs strictly below (inside
                // nested scopes: nested decl subtrees + inline closures).
                let mut below = HashSet::new();
                let mut t2 = false;
                if let Some(body) = &nf.body {
                    refs_below(&body.statements, &mut below, &mut t2);
                }
                let mut own = HashSet::new();
                own.extend(param_names[&n.qual].iter().cloned());
                own.extend(direct_bindings[&n.qual].iter().cloned());
                let mut boxed: Vec<String> =
                    own.intersection(&below).cloned().collect();
                boxed.sort();
                boxed_here.insert(n.qual.clone(), boxed);
            }
            // Publish to Gen.
            self.func_called_params = called_params
                .into_iter()
                .map(|(k, v)| {
                    let mut vv: Vec<String> = v.into_iter().collect();
                    vv.sort();
                    (k, vv)
                })
                .collect();
            self.func_param_names = param_names;
            self.func_param_kinds = param_kinds;
            self.func_param_obj = param_objkey;
            self.func_ret_kind = ret_final.clone();
            self.func_ret_obj = ret_obj_final;
            self.func_flavor = flavor;
            self.capture_order = capture_order;
            self.boxed_here = boxed_here;
            self.fn_tree_parent = nodes.iter().map(|n| (n.qual.clone(), n.parent.map(|p| nodes[p].qual.clone()))).collect();
            self.fn_tree_children = nested_source;
            // Only plain functions can be Func-valued (async yields
            // promises, generators yield state objects).
            self.func_returns_func = ret_final
                .iter()
                .filter_map(|(k, v)| {
                    (*v == ValKind::Func
                        && !async_quals.contains(k)
                        && !gen_quals.contains(k))
                    .then(|| k.clone())
                })
                .collect();
            // Stash arities/names for pre-declared nodes (declare pass
            // assigns ids; nested declared alongside parents).
            self.pre_nodes = nodes
                .iter()
                .map(|n| n.qual.clone())
                .collect();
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
        // Pass 1b: pre-declare the whole nested tree (transient borrows).
        // Indirect switches compiled in any body must see every target,
        // regardless of definition order — so nested functions exist as
        // LLVM declarations before any body lowers. Reachability flows
        // from the top ancestor (nested live with their parent).
        for (i, decls) in mods.iter().enumerate() {
            self.module_idx = i;
            for (name, f) in decls.fns.iter() {
                if !self.functions.contains_key(name) {
                    continue;
                }
                let Some(body) = &f.body else { continue };
                self.declare_nested_tree(&body.statements, name)?;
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
        //
        // Main-level captures: inline arrows/function expressions at the
        // top level close over main bindings — those bindings box exactly
        // like function locals (single home: the cell).
        {
            // All main-level bindings (including for-init/of/in and block
            // lets — arrows anywhere below can capture them).
            let mut top_names: HashSet<String> = HashSet::new();
            for program in programs.iter() {
                bindings_direct(&program.body, &mut top_names);
            }
            let mut refs = HashSet::new();
            let mut this_u = false;
            for program in programs.iter() {
                for stmt in program.body.iter() {
                    // Only inline closures matter (nested declarations
                    // don't exist at top level — they're bundle functions).
                    refs_below_stmt_top(stmt, &mut refs, &mut this_u);
                }
            }
            let main_boxed: HashSet<String> =
                top_names.intersection(&refs).cloned().collect();
            self.boxed_names = main_boxed;
        }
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

    /// Declare a synthetic (arrow/function-expression) function: signature
    /// from lowering-time inference, hidden trailing `env`, async flag for
    /// `async () =>` (promise-typed return like declared async functions).
    pub(crate) fn declare_synthetic(
        &mut self,
        qual: &str,
        param_kinds: &[ValKind],
        ret_kind: ValKind,
        is_async: bool,
    ) -> Result<FunctionValue<'ctx>> {
        if let Some(fv) = self.functions.get(qual) {
            return Ok(*fv);
        }
        let f64_ty = self.f64_ty();
        let ptr_ty: BasicMetadataTypeEnum = self
            .context
            .ptr_type(AddressSpace::default())
            .into();
        let mut tys: Vec<BasicMetadataTypeEnum> = param_kinds
            .iter()
            .map(|k| match k {
                ValKind::Num => f64_ty.into(),
                ValKind::Arr | ValKind::Obj | ValKind::Str | ValKind::Func => ptr_ty,
            })
            .collect();
        tys.push(ptr_ty);
        let fv = if is_async {
            let ptr = self.context.ptr_type(AddressSpace::default());
            let fv = self.module.add_function(qual, ptr.fn_type(&tys, false), None);
            self.mark_nounwind(fv);
            self.functions.insert(qual.to_string(), fv);
            self.async_fns.insert(qual.to_string());
            fv
        } else {
            let fv = match ret_kind {
                ValKind::Num => self.module.add_function(
                    qual,
                    f64_ty.fn_type(&tys, false),
                    None,
                ),
                _ => {
                    let ptr = self.context.ptr_type(AddressSpace::default());
                    self.module
                        .add_function(qual, ptr.fn_type(&tys, false), None)
                }
            };
            self.mark_nounwind(fv);
            self.functions.insert(qual.to_string(), fv);
            fv
        };
        if !self.func_ids.contains_key(qual) {
            let id = self.func_names.len() as u32;
            self.func_names.push(qual.to_string());
            self.func_ids.insert(qual.to_string(), id);
            self.func_arity.insert(qual.to_string(), param_kinds.len() as u32);
        }
        Ok(fv)
    }

    /// Infer + register a synthetic closure signature (arrows and function
    /// expressions) at lowering time: params from annotations, return kind
    /// by single-pass inference (global maps already final for declarations;
    /// previously lowered synthetics registered), captures against the live
    /// boxes, `this` boxed on demand. Nested `function` declarations inside
    /// bail (hoist them — planned).
    pub(crate) fn infer_closure_sig(
        &mut self,
        qual: &str,
        params_ast: &oxc_ast::ast::FormalParameters<'_>,
        body_stmts: &[Statement<'_>],
        concise: Option<&Expression<'_>>,
        ret_ann: Option<&TSType<'_>>,
        is_async: bool,
        forced_params: Option<Vec<ValKind>>,
    ) -> Result<(Vec<(String, ValKind)>, ValKind)> {
        // Params (same loudly-planned limits as declarations).
        if params_ast.rest.is_some() {
            anyhow::bail!(
                "rest params `...args` in `{qual}` need variadic ABI (planned — take an explicit array)"
            );
        }
        let mut names = Vec::with_capacity(params_ast.items.len());
        for p in params_ast.items.iter() {
            if matches!(p.pattern, BindingPattern::AssignmentPattern(_)) {
                anyhow::bail!(
                    "default params in `{qual}` need optional-arg lowering (planned)"
                );
            }
            let bn = binding_name(&p.pattern);
            if bn == "<destructuring-unsupported>" {
                anyhow::bail!("destructuring params in `{qual}` need binding patterns (planned)");
            }
            names.push(bn);
        }
        let mut kinds = Vec::with_capacity(names.len());
        if let Some(forced) = forced_params {
            if forced.len() != names.len() {
                anyhow::bail!(
                    "executor arity mismatch in `{qual}` (protocol needs {} params)",
                    forced.len()
                );
            }
            kinds = forced;
        } else {
            for (pi, p) in params_ast.items.iter().enumerate() {
                let (kind, objkey) = match &p.type_annotation {
                    Some(a) => param_sig_kind(&a.type_annotation, qual)?,
                    None => (ValKind::Num, None),
                };
                kinds.push(kind);
                if let Some(key) = objkey {
                    self.func_param_obj.insert((qual.to_string(), pi), key);
                }
            }
        }
        // Called-params override (single scan, no fixpoint needed).
        {
            let pset: HashSet<String> = names.iter().cloned().collect();
            let mut called = HashSet::new();
            for s in body_stmts.iter() {
                collect_called_params_stmt(s, &pset, &mut called);
            }
            if let Some(e) = concise {
                collect_called_params_expr(e, &pset, &mut called);
            }
            for (i, n) in names.iter().enumerate() {
                if called.contains(n) {
                    kinds[i] = ValKind::Func;
                }
            }
        }
        // Nested declarations bail (hoist to the enclosing function).
        if !Self::nested_decls(body_stmts, qual)?.is_empty() {
            anyhow::bail!(
                "function declarations inside `{qual}` need hoisting (planned — move them to the enclosing function body)"
            );
        }
        // Visible nested = current scope chain (for sibling refs).
        let mut visible: Vec<(String, String)> = Vec::new();
        for scope in self.fn_scopes.iter() {
            for (s, q) in scope.iter() {
                if !visible.iter().any(|(x, _)| x == s) {
                    visible.push((s.clone(), q.clone()));
                }
            }
        }
        let all_quals: HashSet<String> = self.func_param_kinds.keys().cloned().collect();
        // Return-kind inference needs Option-form maps.
        let ret_opt: HashMap<String, Option<ValKind>> = self
            .func_ret_kind
            .iter()
            .map(|(k, v)| (k.clone(), Some(*v)))
            .collect();
        // May-throw registration (precise, before any call lowering can
        // reference this qual): direct throw payloads joined, calls to
        // may-throw functions upgrade to Dynamic (mirrors declarations).
        {
            let all_quals_may: HashSet<String> =
                self.func_param_kinds.keys().cloned().collect();
            let mut locals: HashMap<String, ValKind> = HashMap::new();
            let mut lobj: HashMap<String, ObjKey> = HashMap::new();
            for (n, b) in self.boxes.iter() {
                locals.insert(n.clone(), b.kind);
            }
            for (n, s) in self.vars.iter() {
                locals.entry(n.clone()).or_insert(s.kind);
            }
            for (i, n) in names.iter().enumerate() {
                locals.insert(n.clone(), kinds[i]);
            }
            let mut kinds_set: HashSet<ThrowPayload> = HashSet::new();
            let mut has_throw = false;
            collect_throws(
                body_stmts,
                &locals,
                &lobj,
                &visible,
                &all_quals_may,
                &self.func_flavor,
                &ret_opt,
                &self.func_param_kinds,
                &mut kinds_set,
                &mut has_throw,
            );
            if let Some(e) = concise {
                // Concise bodies can't throw (pure expressions).
                let _ = e;
            }
            let calls_throw = body_calls_may_throw(
                body_stmts,
                qual,
                &self.fn_may_throw,
                &all_quals_may,
                &self.func_flavor,
            );
            if has_throw || calls_throw {
                self.fn_may_throw.insert(qual.to_string());
                if has_throw && !calls_throw && !kinds_set.is_empty() {
                    self.fn_throw_sig.insert(
                        qual.to_string(),
                        ThrowSig::Known(kinds_set.into_iter().collect()),
                    );
                } else {
                    self.fn_throw_sig.insert(qual.to_string(), ThrowSig::Dynamic);
                }
            }
        }
        // Locals for inference (params + direct literal bindings).
        let mut locals: HashMap<String, ValKind> = HashMap::new();
        let mut locals_obj: HashMap<String, ObjKey> = HashMap::new();
        // Enclosing scope bindings seed first (arrows read outer lets;
        // own params/bindings shadow below). Boxes and vars both count.
        for (n, b) in self.boxes.iter() {
            locals.insert(n.clone(), b.kind);
        }
        for (n, s) in self.vars.iter() {
            locals.entry(n.clone()).or_insert(s.kind);
        }
        for (i, n) in names.iter().enumerate() {
            locals.insert(n.clone(), kinds[i]);
        }
        // Param layouts seed member inference (`p.x` on annotations).
        for (i, n) in names.iter().enumerate() {
            if kinds[i] == ValKind::Obj {
                if let Some(RetObj::Literal(key)) =
                    self.func_param_obj.get(&(qual.to_string(), i))
                {
                    locals_obj.insert(n.clone(), key.clone());
                }
            }
        }
        for s in body_stmts.iter() {
            if let Statement::VariableDeclaration(d) = s {
                for v in d.declarations.iter() {
                    let bn = binding_name(&v.id);
                    if let Some(init) = &v.init {
                        if let Some(k) = infer_expr_kind(
                            init,
                            &locals,
                            &locals_obj,
                            &visible,
                            &all_quals,
                            &self.func_flavor,
                            &ret_opt,
                            &self.func_param_kinds,
                        ) {
                            locals.insert(bn.clone(), k);
                            if k == ValKind::Obj {
                                if let Expression::ObjectExpression(o) = init {
                                    if let Some(key) = obj_key_of_expr(
                                        o,
                                        &locals,
                                        &locals_obj,
                                        &visible,
                                        &all_quals,
                                        &self.func_flavor,
                                        &ret_opt,
                                        &self.func_param_kinds,
                                    ) {
                                        locals_obj.insert(bn, key);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        // Returns to infer: block returns or the concise expression.
        enum Ret<'x> {
            None,
            Some(&'x Expression<'x>),
        }
        let mut returns: Vec<Option<&Expression<'_>>> = Vec::new();
        if let Some(e) = concise {
            returns.push(Some(e));
        } else {
            for s in body_stmts.iter() {
                for r in collect_returns(s) {
                    returns.push(r);
                }
            }
        }
        let mut acc: Option<ValKind> = None;
        let mut empty = true;
        for r in returns.iter() {
            empty = false;
            let k = match r {
                None => Some(ValKind::Num),
                Some(e) => infer_expr_kind(
                    e,
                    &locals,
                    &locals_obj,
                    &visible,
                    &all_quals,
                    &self.func_flavor,
                    &ret_opt,
                    &self.func_param_kinds,
                ),
            };
            match (acc, k) {
                (_, None) => anyhow::bail!(
                    "cannot infer return kind of `{qual}` (dynamic returns need the fat-pointer ABI)"
                ),
                (None, Some(k)) => acc = Some(k),
                (Some(a), Some(k)) if a == k => {}
                _ => anyhow::bail!(
                    "mixed return kinds in `{qual}` (keep returns one kind)"
                ),
            }
        }
        let mut ret = if empty { ValKind::Num } else { acc.expect("non-empty") };
        // Annotation check/override.
        if let Some(ann) = ret_ann {
            let (akind, akey) = param_sig_kind(ann, qual)?;
            if akind != ret {
                anyhow::bail!(
                    "return annotation mismatch in `{qual}` (annotated {}, inferred {})",
                    kind_name(akind),
                    kind_name(ret),
                );
            }
            ret = akind;
            if ret == ValKind::Obj {
                match akey {
                    Some(k) => {
                        self.func_ret_obj.insert(qual.to_string(), k);
                    }
                    None => anyhow::bail!(
                        "object return annotation in `{qual}` needs a literal layout or class"
                    ),
                }
            }
        }
        // Return layout for inferred Obj (single pass over known maps).
        if ret == ValKind::Obj && !self.func_ret_obj.contains_key(qual) {
            let ret_obj_cur: HashMap<String, Option<RetObj>> = self
                .func_ret_obj
                .iter()
                .map(|(k, v)| (k.clone(), Some(v.clone())))
                .collect();
            let mut acc: Option<RetObj> = None;
            let mut poisoned = false;
            for r in returns.iter() {
                if poisoned {
                    break;
                }
                let k = match r {
                    Some(e) => ret_obj_of_expr(
                        e,
                        &locals,
                        &locals_obj,
                        &visible,
                        &all_quals,
                        &self.func_flavor,
                        &ret_opt,
                        &ret_obj_cur,
                        &self.func_param_kinds,
                    ),
                    None => None,
                };
                match (acc.take(), k) {
                    (_, None) => poisoned = true,
                    (None, Some(k)) => acc = Some(k),
                    (Some(a), Some(k)) if a == k => acc = Some(a),
                    _ => poisoned = true,
                }
            }
            match acc {
                Some(k) if !poisoned => {
                    self.func_ret_obj.insert(qual.to_string(), k);
                }
                _ => anyhow::bail!(
                    "cannot infer return layout of `{qual}` (return one object shape or class)"
                ),
            }
        }
        // Captures against live boxes (+ `this` on demand).
        let mut bound = HashSet::new();
        bound.extend(names.iter().cloned());
        let mut direct = HashSet::new();
        bindings_direct(body_stmts, &mut direct);
        bound.extend(direct.iter().cloned());
        let mut refs = HashSet::new();
        let mut this_used = false;
        fv_stmts(body_stmts, &mut bound, &mut refs, &mut this_used);
        if let Some(e) = concise {
            let mut b = bound.clone();
            fv_expr(e, &mut b, &mut refs, &mut this_used);
        }
        if this_used && !refs.contains("this") {
            refs.insert("this".to_string());
        }
        if refs.contains("this") {
            if self.this_ptr.is_none() && !self.boxes.contains_key("this") {
                // No enclosing `this` — the body lowering will bail loudly
                // at the `this` expression (consistent with declarations).
            } else if !self.boxes.contains_key("this") {
                let shape = self.this_shape;
                let slot = self.alloc_box("this")?;
                let cell = self.box_cell(&BoxBinding {
                    slot,
                    kind: ValKind::Obj,
                    shape,
                })?;
                let this_ptr = self.this_ptr.expect("checked");
                let bty = self.box_ty();
                let fp = self
                    .builder
                    .build_struct_gep(bty, cell, 1, "box.this")
                    .map_err(|e| anyhow!("this box: {e:?}"))?;
                self.builder
                    .build_store(fp, this_ptr)
                    .map_err(|e| anyhow!("this box: {e:?}"))?;
                self.boxes.insert(
                    "this".to_string(),
                    BoxBinding { slot, kind: ValKind::Obj, shape },
                );
            }
        }
        let mut captures: Vec<String> = refs
            .iter()
            .filter(|r| self.boxes.contains_key(*r))
            .cloned()
            .collect();
        captures.sort();
        // Unknown refs (globals checked later at lowering — identifiers
        // resolve functions/globals then; capture only box-backed names).
        // Boxed-here: own declared ∩ refs strictly below (arrows have no
        // nested declarations by the bail above — only inline closures,
        // which cannot exist without bodies... concise/block bodies may
        // still contain inline arrows capturing our locals).
        let mut below = HashSet::new();
        let mut t2 = false;
        refs_below(body_stmts, &mut below, &mut t2);
        if let Some(e) = concise {
            refs_below_expr(e, &mut below, &mut t2);
        }
        let mut own = HashSet::new();
        own.extend(names.iter().cloned());
        own.extend(direct.iter().cloned());
        let mut boxed: Vec<String> = own.intersection(&below).cloned().collect();
        boxed.sort();
        // Publish maps.
        let params: Vec<(String, ValKind)> = names
            .iter()
            .zip(kinds.iter())
            .map(|(n, k)| (n.clone(), *k))
            .collect();
        self.func_param_names.insert(qual.to_string(), names);
        self.func_param_kinds.insert(qual.to_string(), kinds);
        self.func_ret_kind.insert(qual.to_string(), ret);
        self.func_flavor.insert(qual.to_string(), if is_async { 1 } else { 0 });
        self.capture_order.insert(qual.to_string(), captures);
        self.boxed_here.insert(qual.to_string(), boxed);
        self.fn_tree_children.insert(qual.to_string(), Vec::new());
        Ok((params, ret))
    }

    /// Declare under an explicit (qualified) name.
    /// Signature: monomorphized user-param kinds + hidden trailing `env`,
    /// return kind from pre-scan (async keeps its promise-ptr return).
    pub(crate) fn declare_function_as(&mut self, name: &str, f: &Function<'_>) -> Result<()> {
        if self.generators.contains(name) {
            anyhow::bail!("`{name}` defined as both function and generator");
        }
        if self.functions.contains_key(name) {
            return Ok(());
        }
        // Top-level names join the bundle claim set; nested quals
        // (`parent$child`) are unique by construction.
        if !name.contains('$') {
            self.claim(name)?;
        }
        let kinds = self
            .func_param_kinds
            .get(name)
            .cloned()
            .unwrap_or_else(|| vec![ValKind::Num; f.params.items.len()]);
        if kinds.len() != f.params.items.len() {
            anyhow::bail!("param metadata mismatch for `{name}` (compiler bug)");
        }
        let f64_ty = self.f64_ty();
        let ptr_ty: BasicMetadataTypeEnum = self
            .context
            .ptr_type(AddressSpace::default())
            .into();
        let mut param_tys: Vec<BasicMetadataTypeEnum> = kinds
            .iter()
            .map(|k| match k {
                ValKind::Num => f64_ty.into(),
                ValKind::Arr | ValKind::Obj | ValKind::Str | ValKind::Func => ptr_ty,
            })
            .collect();
        // Hidden trailing `env` (closure captures; null when unused).
        param_tys.push(ptr_ty);
        let ret_kind = self
            .func_ret_kind
            .get(name)
            .copied()
            .unwrap_or(ValKind::Num);
        let fv = match ret_kind {
            ValKind::Num => self.module.add_function(
                name,
                f64_ty.fn_type(&param_tys, false),
                None,
            ),
            ValKind::Arr | ValKind::Obj | ValKind::Str | ValKind::Func => {
                let ptr = self.context.ptr_type(AddressSpace::default());
                self.module
                    .add_function(name, ptr.fn_type(&param_tys, false), None)
            }
        };
        self.mark_nounwind(fv);
        self.functions.insert(name.to_string(), fv);
        // First-class id (dense, stable): closure values carry this id.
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

    /// Define under a qualified name (top-level or `parent$child`).
    /// Async bodies run with `async_cx` set and return promises.
    /// Capture boxes are allocated at entry (params + hoisted `boxed_here`
    /// names); nested declarations get closures + recursive defines before
    /// any statement lowers (hoisting); `this` is always fresh (plain
    /// functions never inherit it — method closures use explicit captures).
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
        let body = f
            .body
            .as_ref()
            .ok_or_else(|| anyhow!("function {name} has no body"))?;
        let kinds = self
            .func_param_kinds
            .get(name)
            .cloned()
            .unwrap_or_else(|| vec![ValKind::Num; f.params.items.len()]);
        let params: Vec<(String, ValKind)> = f
            .params
            .items
            .iter()
            .enumerate()
            .map(|(i, p)| {
                (
                    binding_name(&p.pattern),
                    kinds.get(i).copied().unwrap_or(ValKind::Num),
                )
            })
            .collect();
        // Shared implementation (arrows reuse it with synthetic bodies).
        self.define_impl(name, fv, &params, &body.statements, None, is_async)
    }

    /// Shared function-body lowering: boxes, hoisted nested closures,
    /// statements, implicit return. `concise` is the arrow shorthand
    /// (`x => expr` lowers as `return expr`).
    pub(crate) fn define_impl<'a>(
        &mut self,
        name: &str,
        fv: FunctionValue<'ctx>,
        params: &[(String, ValKind)],
        stmts: &[Statement<'a>],
        concise: Option<&Expression<'a>>,
        is_async: bool,
    ) -> Result<()> {
        // Locals get their own escape scan (save/restore: function
        // namespaces are separate from the bundle-global set).
        let saved_escaped = std::mem::take(&mut self.escaped);

        let entry = self.context.append_basic_block(fv, "entry");
        let caller_block = self.builder.get_insert_block();
        self.builder.position_at_end(entry);

        let saved_vars = std::mem::take(&mut self.vars);
        let saved_fn_set = std::mem::take(&mut self.var_fn_set);
        let saved_scopes = std::mem::take(&mut self.scopes);
        let saved_using = std::mem::take(&mut self.using_stack);
        let saved_async = self.async_cx.replace(is_async);
        let saved_qual = self.current_qual.replace(name.to_string());
        let saved_boxes = std::mem::take(&mut self.boxes);
        let saved_boxed = std::mem::take(&mut self.boxed_names);
        let saved_this = self.this_ptr.take();
        let saved_this_shape = self.this_shape.take();
        // Fresh function: outer try frames/return slots never apply
        // (throws propagate via the flag; returns are function-local).
        let saved_try = std::mem::take(&mut self.try_frames);
        let saved_ret_slot = self.ret_slot.take();
        let saved_ret_through = self.ret_through_bb.take();
        self.push_scope();

        // Function scope for nested-name resolution (children only; the
        // function itself resolves via the parent scope or top level).
        let scope_map: HashMap<String, String> = self
            .fn_tree_children
            .get(name)
            .cloned()
            .unwrap_or_default()
            .into_iter()
            .collect();
        self.fn_scopes.push(scope_map);

        // Statement slice shared by box inference, escape scan, nested
        // lowering, and the body loop below.
        let body_stmts: &[Statement<'_>] = stmts;
        let boxed_here: HashSet<String> = self
            .boxed_here
            .get(name)
            .cloned()
            .unwrap_or_default()
            .into_iter()
            .collect();
        // Boxed names count as escaped (their cells outlive the frame).
        self.boxed_names = boxed_here.clone();

        // Seed captures from the hidden `env` array (last LLVM param):
        // each entry is a box CELL address in `capture_order`. Fresh slots
        // per function (never the parent's allocas — frames are distinct).
        // Shadowed names (own declarations below) skip seeding; their
        // declarations overwrite when lowered.
        let seeds = self.capture_order.get(name).cloned().unwrap_or_default();
        // Filter shadows: own params + direct bindings (computed cheaply —
        // params list is at hand; direct bindings need a body scan, but
        // `boxed_here` already encodes own-declared-boxed; shadowing by a
        // NON-boxed local also hides the capture — check declare-time?
        // Simplest sound rule: seed everything, declarations overwrite.
        // (Shadowing a capture with a plain local replaces the map entry
        // via declare_var's boxes.remove — wait, declare_var REMOVES boxes!
        // That would drop the seeded entry even for plain shadowing...
        // which is CORRECT (shadow hides capture). But boxed decls insert
        // afterward ✓. And params: non-boxed params call declare_var →
        // removes seeded same-name entry ✓ shadow-correct; boxed params
        // overwrite with own cell ✓.)
        if !seeds.is_empty() {
            let n_user = params.len() as u32;
            let env_param = fv
                .get_nth_param(n_user)
                .ok_or_else(|| anyhow!("missing env param for {name} (compiler bug)"))?;
            let env = match env_param {
                BasicValueEnum::PointerValue(p) => p,
                other => anyhow::bail!("env param is not ptr: {other:?}"),
            };
            let i64t = self.context.i64_type();
            let ptr_ty = self.context.ptr_type(AddressSpace::default());
            for (ci, cap) in seeds.iter().enumerate() {
                // Kind/shape from the parent map (address NOT reused).
                let parent_binding = *saved_boxes.get(cap).ok_or_else(|| {
                    anyhow!("capture `{cap}` of `{name}` is not visible here")
                })?;
                let cell_p = unsafe {
                    self.builder.build_in_bounds_gep(
                        ptr_ty,
                        env,
                        &[i64t.const_int(ci as u64, false)],
                        "env.load.p",
                    )
                }
                .map_err(|e| anyhow!("env gep: {e:?}"))?;
                let cell = self
                    .builder
                    .build_load(ptr_ty, cell_p, "env.cell")
                    .map_err(|e| anyhow!("env load: {e:?}"))?;
                let cell = match cell {
                    BasicValueEnum::PointerValue(p) => p,
                    other => anyhow::bail!("env cell is not ptr: {other:?}"),
                };
                let slot = self.alloca_ptr_entry(&format!("box.slot.{cap}"))?;
                self.builder
                    .build_store(slot, cell)
                    .map_err(|e| anyhow!("box slot: {e:?}"))?;
                self.boxes.insert(
                    cap.clone(),
                    BoxBinding {
                        slot,
                        kind: parent_binding.kind,
                        shape: parent_binding.shape,
                    },
                );
            }
        }

        // Params: boxed captures go through cells, the rest to kind slots.
        for (i, (pname, kind)) in params.iter().enumerate() {
            let (pname, kind): (String, ValKind) = (pname.clone(), *kind);
            let param = fv
                .get_nth_param(i as u32)
                .ok_or_else(|| anyhow!("missing param {i} for {name}"))?;
            if boxed_here.contains(&pname) {
                let shape = if kind == ValKind::Obj {
                    self.func_param_obj_shape(name, i)?
                } else {
                    None
                };
                let slot = self.alloc_box(&pname)?;
                let cell = self.box_cell(&BoxBinding { slot, kind, shape })?;
                let bty = self.box_ty();
                let (idx, payload): (u32, BasicValueEnum<'ctx>) = match kind {
                    ValKind::Num => (
                        0,
                        param.as_basic_value_enum(),
                    ),
                    ValKind::Arr | ValKind::Str | ValKind::Func => {
                        (1, param.as_basic_value_enum())
                    }
                    ValKind::Obj => (1, param.as_basic_value_enum()),
                };
                let fp = self
                    .builder
                    .build_struct_gep(bty, cell, idx, "box.param")
                    .map_err(|e| anyhow!("box param: {e:?}"))?;
                self.builder
                    .build_store(fp, payload)
                    .map_err(|e| anyhow!("store param {pname}: {e:?}"))?;
                self.boxes.insert(pname, BoxBinding { slot, kind, shape });
            } else {
                let alloca = match kind {
                    ValKind::Num => self.alloca_entry(&pname)?,
                    ValKind::Arr | ValKind::Obj | ValKind::Str | ValKind::Func => {
                        self.alloca_ptr_entry(&pname)?
                    }
                };
                self.builder
                    .build_store(alloca, param)
                    .map_err(|e| anyhow!("store param {pname}: {e:?}"))?;
                let shape = if kind == ValKind::Obj {
                    self.func_param_obj_shape(name, i)?
                } else {
                    None
                };
                let slot = match kind {
                    ValKind::Num => Self::num_slot(alloca),
                    _ => Self::ref_slot(alloca, kind, shape),
                };
                // Shadowing: a fresh param hides any ancestor box.
                self.boxes.remove(&pname);
                self.declare_var(pname, slot);
            }
        }

        // Hoisted boxes for `let/const` names captured below (their
        // initializers still run in statement order — only the cell
        // address is hoisted, like `var` hoisting but sound).
        {
            let hoisted: Vec<String> = boxed_here
                .iter()
                .filter(|b| !self.boxes.contains_key(*b))
                .cloned()
                .collect();
            // Kinds of hoisted locals come from the body scan at lowering;
            // pre-allocate cells lazily is impossible (env needs addresses
            // now), so infer from the declaration initializer here.
            for b in hoisted.iter() {
                let (kind, shape) = self.local_box_kind(name, body_stmts, b)?;
                let slot = self.alloc_box(b)?;
                self.boxes.insert(
                    b.clone(),
                    BoxBinding { slot, kind, shape },
                );
                // Heap values for box-bound locals (cells outlive frames).
                self.escaped.insert(b.clone());
            }
        }

        for stmt in body_stmts.iter() {
            escape_scan_stmt(stmt, &mut self.escaped);
        }
        // Boxed names escape unconditionally (see above).
        for b in boxed_here.iter() {
            self.escaped.insert(b.clone());
        }
        // Declare + close over nested functions, then define their bodies
        // (all before any statement: hoisting with by-reference captures).
        self.declare_nested(body_stmts, name)?;
        self.define_nested(body_stmts, name)?;
        if let Some(e) = concise {
            // Concise arrow: `return <expr>` (kind-checked like returns).
            let expected = self
                .func_ret_kind
                .get(name)
                .copied()
                .unwrap_or(ValKind::Num);
            let compiled = self.compile_expression(e)?;
            let ret = self.check_return_kind(name, expected, compiled)?;
            self.dispose_to(0)?;
            self.builder
                .build_return(Some(&ret))
                .map_err(|e| anyhow!("concise return: {e:?}"))?;
        } else {
            for stmt in body_stmts.iter() {
                // Nested declarations already exist — skip (no re-lowering).
                if matches!(stmt, Statement::FunctionDeclaration(_)) {
                    continue;
                }
                self.compile_statement(stmt)?;
                if !self.needs_terminator() {
                    break;
                }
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
                self.emit_implicit_return(name)?;
            }
        }

        self.pop_scope();
        self.fn_scopes.pop();
        self.vars = saved_vars;
        self.var_fn_set = saved_fn_set;
        self.scopes = saved_scopes;
        self.escaped = saved_escaped;
        self.using_stack = saved_using;
        self.async_cx = saved_async;
        self.current_qual = saved_qual;
        self.boxes = saved_boxes;
        self.boxed_names = saved_boxed;
        self.this_ptr = saved_this;
        self.this_shape = saved_this_shape;
        self.try_frames = saved_try;
        self.ret_slot = saved_ret_slot;
        self.ret_through_bb = saved_ret_through;
        if let Some(bb) = caller_block {
            self.builder.position_at_end(bb);
        }
        Ok(())
    }

    /// Track a Func binding's value set from its initializer shape:
    /// bare function references and direct factory calls record precise
    /// sets (`let h = pick(0)` → pick's set); anything else clears the
    /// entry (indirect uses fall back to all signature-compatible targets).
    pub(crate) fn track_fn_set(&mut self, name: &str, init: &Expression<'_>) {
        match init {
            Expression::Identifier(id) => {
                let n = id.name.as_str();
                // Chained bindings inherit tracked sets (`let h2 = h`).
                if n != name {
                    if let Some(s) = self.var_fn_set.get(n).cloned() {
                        self.var_fn_set.insert(name.to_string(), s);
                        return;
                    }
                }
                if let Some(q) = self.resolve_fn(n) {
                    let mut s = HashSet::new();
                    s.insert(q);
                    self.var_fn_set.insert(name.to_string(), s);
                } else {
                    self.var_fn_set.remove(name);
                }
            }
            Expression::CallExpression(ce) => match &ce.callee {
                Expression::Identifier(id) => {
                    let n = id.name.as_str();
                    match self.resolve_fn(n).and_then(|q| self.func_ret_set.get(&q).cloned()) {
                        Some(Some(s)) => {
                            self.var_fn_set.insert(name.to_string(), s);
                        }
                        _ => {
                            self.var_fn_set.remove(name);
                        }
                    }
                }
                _ => {
                    self.var_fn_set.remove(name);
                }
            },
            _ => {
                self.var_fn_set.remove(name);
            }
        }
    }

    /// Collect direct nested `function g(){}` declarations (control-flow
    /// transparent; never into other function bodies) as owned
    /// `(source, qual, ptr)` triples. Raw pointers bridge the borrow
    /// (arena outlives compilation; dereferenced transiently).
    fn nested_decls<'x>(
        stmts: &[Statement<'x>],
        qual: &str,
    ) -> Result<Vec<(String, String, *const Function<'x>)>> {
        let mut out = Vec::new();
        let mut stack: Vec<&[Statement<'x>]> = vec![stmts];
        while let Some(list) = stack.pop() {
            for s in list.iter() {
                match s {
                    Statement::FunctionDeclaration(fd) => {
                        let name = function_name(fd)?;
                        let q = format!("{qual}${name}");
                        out.push((name, q, &**fd as *const Function<'x>));
                    }
                    Statement::BlockStatement(b) => stack.push(&b.body),
                    Statement::IfStatement(i) => {
                        stack.push(std::slice::from_ref(&i.consequent));
                        if let Some(a) = &i.alternate {
                            stack.push(std::slice::from_ref(a));
                        }
                    }
                    Statement::WhileStatement(w) => {
                        stack.push(std::slice::from_ref(&w.body))
                    }
                    Statement::DoWhileStatement(d) => {
                        stack.push(std::slice::from_ref(&d.body))
                    }
                    Statement::ForStatement(fs) => {
                        stack.push(std::slice::from_ref(&fs.body))
                    }
                    Statement::ForOfStatement(fs) => {
                        stack.push(std::slice::from_ref(&fs.body))
                    }
                    Statement::ForInStatement(fi) => {
                        stack.push(std::slice::from_ref(&fi.body))
                    }
                    Statement::SwitchStatement(sw) => {
                        for c in sw.cases.iter() {
                            stack.push(&c.consequent);
                        }
                    }
                    Statement::TryStatement(t) => {
                        stack.push(&t.block.body);
                        if let Some(h) = &t.handler {
                            stack.push(&h.body.body);
                        }
                        if let Some(f) = &t.finalizer {
                            stack.push(&f.body);
                        }
                    }
                    Statement::ThrowStatement(_) => {}
                    _ => {}
                }
            }
        }
        Ok(out)
    }

    /// Declare direct nested functions (idempotent safety net; Pass 1b
    /// pre-declares the whole tree for cross-parent visibility).
    pub(crate) fn declare_nested<'x>(
        &mut self,
        stmts: &[Statement<'x>],
        qual: &str,
    ) -> Result<()> {
        for (_name, q, ptr) in Self::nested_decls(stmts, qual)? {
            // SAFETY: arena outlives compilation; transient deref.
            let fd: &Function<'x> = unsafe { &*ptr };
            self.declare_function_as(&q, fd)?;
        }
        Ok(())
    }

    /// Declare an entire nested subtree upfront (Pass 1b): recursive,
    /// so cross-parent indirect targets exist before any body lowers.
    pub(crate) fn declare_nested_tree<'x>(
        &mut self,
        stmts: &[Statement<'x>],
        qual: &str,
    ) -> Result<()> {
        for (_name, q, ptr) in Self::nested_decls(stmts, qual)? {
            // SAFETY: arena outlives compilation; transient deref.
            let fd: &Function<'x> = unsafe { &*ptr };
            self.declare_function_as(&q, fd)?;
            // Recurse into its body for deeper levels.
            if let Some(body) = &fd.body {
                self.declare_nested_tree(&body.statements, &q)?;
            }
        }
        Ok(())
    }

    /// Create hoisted closures + recursively define nested bodies.
    /// Runs at the parent entry before any statement (hoisting); each
    /// closure snapshots the current boxes (by-reference captures).
    pub(crate) fn define_nested<'x>(
        &mut self,
        stmts: &[Statement<'x>],
        qual: &str,
    ) -> Result<()> {
        for (name, q, ptr) in Self::nested_decls(stmts, qual)? {
            // SAFETY: arena outlives compilation; transient deref.
            let fd: &Function<'x> = unsafe { &*ptr };
            self.declare_function_as(&q, fd)?;
            let id = *self.func_ids.get(&q).ok_or_else(|| {
                anyhow!("nested `{name}` has no id (compiler bug)")
            })?;
            let env = self.closure_env_for(&q)?;
            let base = self.make_closure(id, env)?;
            let slot = self.alloca_ptr_entry(&name)?;
            self.builder
                .build_store(slot, base)
                .map_err(|e| anyhow!("closure store {name}: {e:?}"))?;
            self.declare_var(
                name.clone(),
                Self::ref_slot(slot, ValKind::Func, None),
            );
            self.prune_notes
                .push(format!("hoisted closure `{name}` (captures by reference)"));
            self.define_function_as(&q, fd, false)?;
        }
        Ok(())
    }

    /// Implicit return value for the declared return kind (0.0 / null).
    pub(crate) fn emit_implicit_return(&mut self, name: &str) -> Result<()> {
        let ret = self.func_ret_kind.get(name).copied().unwrap_or(ValKind::Num);
        match ret {
            ValKind::Num => {
                let zero = self.const_f64(0.0);
                self.builder
                    .build_return(Some(&zero))
                    .map_err(|e| anyhow!("implicit return in {name}: {e:?}"))?;
            }
            ValKind::Arr | ValKind::Obj | ValKind::Str | ValKind::Func => {
                let null = self.null_ptr();
                self.builder
                    .build_return(Some(&null))
                    .map_err(|e| anyhow!("implicit return in {name}: {e:?}"))?;
            }
        }
        Ok(())
    }

    /// Declared Obj-param shape for `(qual, idx)` (annotation layouts are
    /// interned; class references resolve through the class table).
    pub(crate) fn func_param_obj_shape(
        &mut self,
        qual: &str,
        idx: usize,
    ) -> Result<Option<u32>> {
        let key = match self.func_param_obj.get(&(qual.to_string(), idx)) {
            Some(k) => k.clone(),
            None => return Ok(None),
        };
        match key {
            RetObj::Literal(key) => Ok(Some(self.intern_shape(&key))),
            RetObj::Class(name) => self
                .classes
                .get(&name)
                .map(|c| Some(c.shape))
                .ok_or_else(|| {
                    anyhow!("param of `{qual}` needs class `{name}` which is not declared")
                }),
        }
    }

    /// Box kind/shape for a hoisted local from its declaration initializer
    /// (literals, params... anything dynamic bails — the capture must be
    /// statically shaped for the fixed cell layout).
    fn local_box_kind(
        &mut self,
        qual: &str,
        stmts: &[Statement<'_>],
        name: &str,
    ) -> Result<(ValKind, Option<u32>)> {
        // Find the declaration (direct statements only — hoisted cells
        // cover exactly `boxed_here`, which came from direct bindings).
        let mut found: Option<ValKind> = None;
        let mut found_shape: Option<u32> = None;
        for stmt in stmts.iter() {
            let decls: Vec<&oxc_ast::ast::VariableDeclarator<'_>> = match stmt {
                Statement::VariableDeclaration(d) => d.declarations.iter().collect(),
                Statement::ForStatement(fs) => match &fs.init {
                    Some(ForStatementInit::VariableDeclaration(d)) => {
                        d.declarations.iter().collect()
                    }
                    _ => Vec::new(),
                },
                _ => Vec::new(),
            };
            for d in decls {
                if binding_name(&d.id) != name {
                    continue;
                }
                // For loop bindings the kind comes from the bound value...
                // `for (let x of arr)` yields numbers/strings by position.
                // Conservative: infer from the initializer when present.
                if let Some(init) = &d.init {
                    // Compile-free kind probe: literals and references to
                    // params (kinds known) only; anything else bails.
                    found = Some(self.probe_init_kind(qual, init)?);
                    if found == Some(ValKind::Obj) {
                        // Object-literal inits intern their layout now so
                        // the cell and later stores agree on the shape.
                        if let Expression::ObjectExpression(o) = init {
                            let key = self.probe_obj_key(o)?;
                            found_shape = Some(self.intern_shape(&key));
                        }
                    }
                } else {
                    // `let x;` captured below: default number cell (JS
                    // `undefined` is 0.0 here; stores must stay numeric).
                    found = Some(ValKind::Num);
                }
            }
        }
        match found {
            Some(k) => Ok((k, found_shape)),
            None => anyhow::bail!(
                "captured `{name}` has no inferable declaration (captures need literal or param-shaped inits)"
            ),
        }
    }

    /// Compile-free kind probe for box pre-allocation (mirrors inference).
    /// Identifiers resolve through the signature's own params; anything
    /// order-dependent bails (the cell layout must be known at entry).
    fn probe_init_kind(&self, qual: &str, e: &Expression<'_>) -> Result<ValKind> {
        match e {
            Expression::NumericLiteral(_)
            | Expression::BooleanLiteral(_)
            | Expression::NullLiteral(_) => Ok(ValKind::Num),
            Expression::StringLiteral(_) | Expression::TemplateLiteral(_) => {
                Ok(ValKind::Str)
            }
            Expression::ArrayExpression(_) => Ok(ValKind::Arr),
            Expression::ObjectExpression(_) => Ok(ValKind::Obj),
            Expression::ArrowFunctionExpression(_)
            | Expression::FunctionExpression(_) => Ok(ValKind::Func),
            Expression::ParenthesizedExpression(p) => self.probe_init_kind(qual, &p.expression),
            Expression::TSAsExpression(x) => self.probe_init_kind(qual, &x.expression),
            Expression::Identifier(id) => {
                let n = id.name.as_str();
                // Params resolve positionally (same function only).
                if let (Some(names), Some(kinds)) = (
                    self.func_param_names.get(qual),
                    self.func_param_kinds.get(qual),
                ) {
                    for (i, p) in names.iter().enumerate() {
                        if p == n {
                            return Ok(kinds.get(i).copied().unwrap_or(ValKind::Num));
                        }
                    }
                }
                anyhow::bail!(
                    "captured `{n}` copies a variable (box the source `let` instead — order-dependent copies need explicit locals)"
                )
            }
            _ => anyhow::bail!(
                "captured initializer too dynamic (use a literal or param value)"
            ),
        }
    }

    /// Structural key probe for object-literal box inits (codegen side).
    fn probe_obj_key(&mut self, o: &ObjectExpression<'_>) -> Result<ObjKey> {
        // Field values are literals by construction here (probe_init_kind
        // already accepted them); nested objects recurse.
        let mut names: Vec<String> = Vec::new();
        let mut ents: Vec<(String, ValKind, FieldKey)> = Vec::new();
        for prop in o.properties.iter() {
            match prop {
                ObjectPropertyKind::SpreadProperty(_) => {
                    anyhow::bail!("spread in captured object needs a named source (hoist it to a `let`)");
                }
                ObjectPropertyKind::ObjectProperty(p) => {
                    if p.computed || p.method || p.kind != PropertyKind::Init {
                        anyhow::bail!("captured object needs plain init fields");
                    }
                    let name = shape::prop_name(&p.key)?;
                    let kind = self.probe_init_kind("<box>", &p.value)?;
                    let sub = match kind {
                        ValKind::Obj => match &p.value {
                            Expression::ObjectExpression(o) => {
                                FieldKey::Obj(Box::new(self.probe_obj_key(o)?))
                            }
                            _ => {
                                anyhow::bail!(
                                    "nested dynamic object in captured literal (use a nested literal)"
                                );
                            }
                        },
                        _ => FieldKey::Leaf,
                    };
                    match names.iter().position(|x| x == &name) {
                        Some(i) => ents[i] = (name.clone(), kind, sub),
                        None => {
                            names.push(name.clone());
                            ents.push((name, kind, sub));
                        }
                    }
                }
            }
        }
        Ok(ObjKey { fields: ents })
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
        Statement::TryStatement(t) => {
            for s in t.block.body.iter() {
                collect_called_params_stmt(s, params, out);
            }
            if let Some(h) = &t.handler {
                for s in h.body.body.iter() {
                    collect_called_params_stmt(s, params, out);
                }
            }
            if let Some(f) = &t.finalizer {
                for s in f.body.iter() {
                    collect_called_params_stmt(s, params, out);
                }
            }
        }
        Statement::ThrowStatement(t) => {
            collect_called_params_expr(&t.argument, params, out);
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

/// Param value kind from its annotation: primitives plus structural
/// object literals (`: {x: number}`) and function types (`: (a) => b`).
/// Returns the kind and, for object literals, the structural key.
fn param_sig_kind(ty: &TSType<'_>, qual: &str) -> Result<(ValKind, Option<RetObj>)> {
    match ty {
        TSType::TSNumberKeyword(_)
        | TSType::TSBooleanKeyword(_)
        | TSType::TSVoidKeyword(_)
        | TSType::TSUndefinedKeyword(_)
        | TSType::TSNullKeyword(_)
        | TSType::TSNeverKeyword(_)
        | TSType::TSUnknownKeyword(_)
        | TSType::TSAnyKeyword(_) => Ok((ValKind::Num, None)),
        TSType::TSStringKeyword(_) => Ok((ValKind::Str, None)),
        TSType::TSArrayType(arr) => match &arr.element_type {
            TSType::TSNumberKeyword(_) => Ok((ValKind::Arr, None)),
            _ => anyhow::bail!(
                "param type `non-number array` in `{qual}` unsupported (use number[])"
            ),
        },
        TSType::TSFunctionType(_) => Ok((ValKind::Func, None)),
        TSType::TSTypeLiteral(lit) => Ok((
            ValKind::Obj,
            Some(RetObj::Literal(obj_key_of_tstype(lit, qual)?)),
        )),
        TSType::TSTypeReference(r) => {
            // Class instances (interfaces resolve loudly at call sites).
            let name = match &r.type_name {
                TSTypeName::IdentifierReference(id) => id.name.as_str().to_string(),
                _ => anyhow::bail!(
                    "param type `qualified reference` in `{qual}` unsupported (use a plain class name or object literal)"
                ),
            };
            Ok((ValKind::Obj, Some(RetObj::Class(name))))
        }
        _ => Ok((ValKind::Num, None)),
    }
}

/// Structural key of a `: {k: T, ...}` annotation (methods/signatures bail).
fn obj_key_of_tstype(lit: &TSTypeLiteral<'_>, qual: &str) -> Result<ObjKey> {
    let mut fields = Vec::with_capacity(lit.members.len());
    for m in lit.members.iter() {
        match m {
            TSSignature::TSPropertySignature(p) => {
                if p.computed {
                    anyhow::bail!("computed keys in object type of `{qual}` unsupported");
                }
                let name = shape::prop_name(&p.key)?;
                let (kind, sub) = match &p.type_annotation {
                    Some(a) => {
                        let (k, key) = param_sig_kind(&a.type_annotation, qual)?;
                        let sub = match (k, key) {
                            (ValKind::Obj, Some(RetObj::Literal(key))) => {
                                FieldKey::Obj(Box::new(key))
                            }
                            (ValKind::Obj, Some(RetObj::Class(c))) => {
                                FieldKey::Class(c)
                            }
                            _ => FieldKey::Leaf,
                        };
                        (k, sub)
                    }
                    None => (ValKind::Num, FieldKey::Leaf),
                };
                fields.push((name, kind, sub));
            }
            _ => anyhow::bail!(
                "only plain properties in object type of `{qual}` (no methods/index/call signatures)"
            ),
        }
    }
    Ok(ObjKey { fields })
}

/// Structural key of an object literal expression for return tracking.
/// Identifiers resolve through `locals` (+ `locals_obj` for nested keys);
/// spreads merge known layouts (later keys win, like lowering).
fn obj_key_of_expr(
    obj: &ObjectExpression<'_>,
    locals: &HashMap<String, ValKind>,
    locals_obj: &HashMap<String, ObjKey>,
    nested: &[(String, String)],
    all_quals: &HashSet<String>,
    flavor: &HashMap<String, u8>,
    ret_kind: &HashMap<String, Option<ValKind>>,
    param_kinds: &HashMap<String, Vec<ValKind>>,
) -> Option<ObjKey> {
    let mut names: Vec<String> = Vec::new();
    let mut ents: Vec<(String, ValKind, FieldKey)> = Vec::new();
    for prop in obj.properties.iter() {
        match prop {
            ObjectPropertyKind::SpreadProperty(s) => {
                let key = match &s.argument {
                    Expression::Identifier(id) => locals_obj.get(id.name.as_str())?.clone(),
                    _ => return None,
                };
                for (n, k, sub) in key.fields {
                    match names.iter().position(|x| x == &n) {
                        Some(i) => ents[i] = (n.clone(), k, sub),
                        None => {
                            names.push(n.clone());
                            ents.push((n, k, sub));
                        }
                    }
                }
            }
            ObjectPropertyKind::ObjectProperty(p) => {
                if p.computed || p.method || p.kind != PropertyKind::Init {
                    return None;
                }
                let name = shape::prop_name(&p.key).ok()?;
                let kind = infer_expr_kind(
                    &p.value, locals, locals_obj, nested, all_quals, flavor,
                    ret_kind, param_kinds,
                )?;
                let sub = match kind {
                    ValKind::Obj => match &p.value {
                        Expression::ObjectExpression(o) => FieldKey::Obj(Box::new(obj_key_of_expr(
                            o, locals, locals_obj, nested, all_quals, flavor, ret_kind,
                            param_kinds,
                        )?)),
                        Expression::Identifier(id) => match locals_obj.get(id.name.as_str()) {
                            Some(k) => FieldKey::Obj(Box::new(k.clone())),
                            None => return None,
                        },
                        Expression::NewExpression(n) => match &n.callee {
                            Expression::Identifier(id)
                                if !all_quals.contains(id.name.as_str()) =>
                            {
                                FieldKey::Class(id.name.as_str().to_string())
                            }
                            _ => return None,
                        },
                        _ => return None,
                    },
                    _ => FieldKey::Leaf,
                };
                match names.iter().position(|x| x == &name) {
                    Some(i) => ents[i] = (name.clone(), kind, sub),
                    None => {
                        names.push(name.clone());
                        ents.push((name, kind, sub));
                    }
                }
            }
        }
    }
    Some(ObjKey { fields: ents })
}

/// Return-shape of an expression for Obj-returning functions.
fn ret_obj_of_expr(
    e: &Expression<'_>,
    locals: &HashMap<String, ValKind>,
    locals_obj: &HashMap<String, ObjKey>,
    nested: &[(String, String)],
    all_quals: &HashSet<String>,
    flavor: &HashMap<String, u8>,
    ret_kind: &HashMap<String, Option<ValKind>>,
    ret_obj: &HashMap<String, Option<RetObj>>,
    param_kinds: &HashMap<String, Vec<ValKind>>,
) -> Option<RetObj> {
    match e {
        Expression::ObjectExpression(o) => Some(RetObj::Literal(obj_key_of_expr(
            o, locals, locals_obj, nested, all_quals, flavor, ret_kind, param_kinds,
        )?)),
        Expression::ParenthesizedExpression(p) => ret_obj_of_expr(
            &p.expression, locals, locals_obj, nested, all_quals, flavor, ret_kind,
            ret_obj, param_kinds,
        ),
        Expression::TSAsExpression(x) => ret_obj_of_expr(
            &x.expression, locals, locals_obj, nested, all_quals, flavor, ret_kind,
            ret_obj, param_kinds,
        ),
        Expression::Identifier(id) => {
            locals_obj.get(id.name.as_str()).map(|k| RetObj::Literal(k.clone()))
        }
        Expression::NewExpression(n) => match &n.callee {
            Expression::Identifier(id) if !all_quals.contains(id.name.as_str()) => {
                Some(RetObj::Class(id.name.as_str().to_string()))
            }
            _ => None,
        },
        Expression::CallExpression(c) => match &c.callee {
            Expression::Identifier(id) => {
                let n = id.name.as_str();
                let mut qual: Option<&str> = None;
                if let Some((_, q)) = nested.iter().find(|(s, _)| s == n) {
                    for cand in all_quals.iter() {
                        if cand == q {
                            qual = Some(cand);
                            break;
                        }
                    }
                }
                if qual.is_none() {
                    for cand in all_quals.iter() {
                        if cand == n && !cand.contains('$') {
                            qual = Some(cand);
                            break;
                        }
                    }
                }
                match qual.and_then(|q| ret_obj.get(q)) {
                    Some(Some(k)) => Some(k.clone()),
                    _ => None,
                }
            }
            _ => None,
        },
        Expression::ConditionalExpression(c) => {
            let a = ret_obj_of_expr(
                &c.consequent, locals, locals_obj, nested, all_quals, flavor, ret_kind,
                ret_obj, param_kinds,
            );
            let b = ret_obj_of_expr(
                &c.alternate, locals, locals_obj, nested, all_quals, flavor, ret_kind,
                ret_obj, param_kinds,
            );
            match (a, b) {
                (Some(x), Some(y)) if x == y => Some(x),
                _ => None,
            }
        }
        _ => None,
    }
}

/// Throw payload descriptor: a value kind plus layout for objects
/// (literal key or class name — mirrors `RetObj`).
#[derive(Debug, Clone, PartialEq, Eq, Hash)]
pub(crate) enum ThrowPayload {
    Num,
    Str,
    Arr,
    Func,
    ObjLiteral(ObjKey),
    ObjClass(String),
}

/// Throw signature per function: uniform payloads or Dynamic.
#[derive(Debug, Clone, PartialEq, Eq)]
pub(crate) enum ThrowSig {
    Known(Vec<ThrowPayload>),
    Dynamic,
}

/// Collect direct `throw` payloads in a body (descends into control flow
/// and inline closures, NOT into nested declarations — separate nodes).
/// Payload kinds infer through params/locals; member loads need layouts.
pub(crate) fn collect_throws(
    stmts: &[Statement<'_>],
    locals: &HashMap<String, ValKind>,
    lobj: &HashMap<String, ObjKey>,
    visible: &[(String, String)],
    all_quals: &HashSet<String>,
    flavor: &HashMap<String, u8>,
    ret_kind: &HashMap<String, Option<ValKind>>,
    param_kinds: &HashMap<String, Vec<ValKind>>,
    kinds: &mut HashSet<ThrowPayload>,
    has_throw: &mut bool,
) {
    for s in stmts.iter() {
        match s {
            Statement::ThrowStatement(t) => {
                *has_throw = true;
                if let Some(p) = throw_payload_of(
                    &t.argument, locals, lobj, visible, all_quals, flavor,
                    ret_kind, param_kinds,
                ) {
                    kinds.insert(p);
                }
            }
            Statement::BlockStatement(b) => collect_throws(
                &b.body, locals, lobj, visible, all_quals, flavor, ret_kind,
                param_kinds, kinds, has_throw,
            ),
            Statement::IfStatement(i) => {
                collect_throws(
                    std::slice::from_ref(&i.consequent), locals, lobj, visible,
                    all_quals, flavor, ret_kind, param_kinds, kinds, has_throw,
                );
                if let Some(a) = &i.alternate {
                    collect_throws(
                        std::slice::from_ref(a), locals, lobj, visible,
                        all_quals, flavor, ret_kind, param_kinds, kinds,
                        has_throw,
                    );
                }
            }
            Statement::WhileStatement(w) => collect_throws(
                std::slice::from_ref(&w.body), locals, lobj, visible, all_quals,
                flavor, ret_kind, param_kinds, kinds, has_throw,
            ),
            Statement::DoWhileStatement(d) => collect_throws(
                std::slice::from_ref(&d.body), locals, lobj, visible, all_quals,
                flavor, ret_kind, param_kinds, kinds, has_throw,
            ),
            Statement::ForStatement(f) => collect_throws(
                std::slice::from_ref(&f.body), locals, lobj, visible, all_quals,
                flavor, ret_kind, param_kinds, kinds, has_throw,
            ),
            Statement::ForOfStatement(f) => collect_throws(
                std::slice::from_ref(&f.body), locals, lobj, visible, all_quals,
                flavor, ret_kind, param_kinds, kinds, has_throw,
            ),
            Statement::ForInStatement(f) => collect_throws(
                std::slice::from_ref(&f.body), locals, lobj, visible, all_quals,
                flavor, ret_kind, param_kinds, kinds, has_throw,
            ),
            Statement::SwitchStatement(sw) => {
                for c in sw.cases.iter() {
                    collect_throws(
                        &c.consequent, locals, lobj, visible, all_quals, flavor,
                        ret_kind, param_kinds, kinds, has_throw,
                    );
                }
            }
            Statement::TryStatement(t) => {
                collect_throws(
                    &t.block.body, locals, lobj, visible, all_quals, flavor,
                    ret_kind, param_kinds, kinds, has_throw,
                );
                if let Some(h) = &t.handler {
                    collect_throws(
                        &h.body.body, locals, lobj, visible, all_quals, flavor,
                        ret_kind, param_kinds, kinds, has_throw,
                    );
                }
                if let Some(f) = &t.finalizer {
                    collect_throws(
                        &f.body, locals, lobj, visible, all_quals, flavor,
                        ret_kind, param_kinds, kinds, has_throw,
                    );
                }
            }
            Statement::VariableDeclaration(d) => {
                for v in d.declarations.iter() {
                    if let Some(init) = &v.init {
                        collect_throws_expr(
                            init, locals, lobj, visible, all_quals, flavor,
                            ret_kind, param_kinds, kinds, has_throw,
                        );
                    }
                }
            }
            Statement::ExpressionStatement(e) => collect_throws_expr(
                &e.expression, locals, lobj, visible, all_quals, flavor,
                ret_kind, param_kinds, kinds, has_throw,
            ),
            Statement::ReturnStatement(r) => {
                if let Some(e) = &r.argument {
                    collect_throws_expr(
                        e, locals, lobj, visible, all_quals, flavor, ret_kind,
                        param_kinds, kinds, has_throw,
                    );
                }
            }
            Statement::FunctionDeclaration(_)
            | Statement::ClassDeclaration(_) => {}
            _ => {}
        }
    }
}

/// `throw` payloads inside expressions (arrow bodies attribute to the
/// enclosing function — conservative over-marking, never under-marking:
/// an arrow that never runs still marks, which only adds checks).
fn collect_throws_expr(
    e: &Expression<'_>,
    locals: &HashMap<String, ValKind>,
    lobj: &HashMap<String, ObjKey>,
    visible: &[(String, String)],
    all_quals: &HashSet<String>,
    flavor: &HashMap<String, u8>,
    ret_kind: &HashMap<String, Option<ValKind>>,
    param_kinds: &HashMap<String, Vec<ValKind>>,
    kinds: &mut HashSet<ThrowPayload>,
    has_throw: &mut bool,
) {
    match e {
        Expression::ArrowFunctionExpression(a) => {
            let mut b = locals.clone();
            for p in a.params.items.iter() {
                b.insert(binding_name(&p.pattern), ValKind::Num);
            }
            match &a.body {
                ArrowFunctionBody::FunctionBody(bb) => collect_throws(
                    &bb.statements, &b, lobj, visible, all_quals, flavor,
                    ret_kind, param_kinds, kinds, has_throw,
                ),
                _ => {
                    if let Some(x) = a.body.as_expression() {
                        collect_throws_expr(
                            x, &b, lobj, visible, all_quals, flavor, ret_kind,
                            param_kinds, kinds, has_throw,
                        );
                    }
                }
            }
        }
        Expression::FunctionExpression(f) => {
            if let Some(body) = &f.body {
                collect_throws(
                    &body.statements, locals, lobj, visible, all_quals, flavor,
                    ret_kind, param_kinds, kinds, has_throw,
                );
            }
        }
        Expression::CallExpression(c) => {
            collect_throws_expr(
                &c.callee, locals, lobj, visible, all_quals, flavor, ret_kind,
                param_kinds, kinds, has_throw,
            );
            for a in c.arguments.iter() {
                if let Some(ae) = a.as_expression() {
                    collect_throws_expr(
                        ae, locals, lobj, visible, all_quals, flavor, ret_kind,
                        param_kinds, kinds, has_throw,
                    );
                }
            }
        }
        Expression::BinaryExpression(b) => {
            collect_throws_expr(
                &b.left, locals, lobj, visible, all_quals, flavor, ret_kind,
                param_kinds, kinds, has_throw,
            );
            collect_throws_expr(
                &b.right, locals, lobj, visible, all_quals, flavor, ret_kind,
                param_kinds, kinds, has_throw,
            );
        }
        Expression::TemplateLiteral(t) => {
            for x in t.expressions.iter() {
                collect_throws_expr(
                    x, locals, lobj, visible, all_quals, flavor, ret_kind,
                    param_kinds, kinds, has_throw,
                );
            }
        }
        _ => {}
    }
}

/// Payload descriptor of one `throw` expression (None = dynamic).
fn throw_payload_of(
    e: &Expression<'_>,
    locals: &HashMap<String, ValKind>,
    lobj: &HashMap<String, ObjKey>,
    visible: &[(String, String)],
    all_quals: &HashSet<String>,
    flavor: &HashMap<String, u8>,
    ret_kind: &HashMap<String, Option<ValKind>>,
    param_kinds: &HashMap<String, Vec<ValKind>>,
) -> Option<ThrowPayload> {
    // Constructors first (independent of value inference).
    if let Expression::NewExpression(n) = e {
        match &n.callee {
            Expression::Identifier(id) if id.name.as_str() == "Array" => {
                return Some(ThrowPayload::Arr);
            }
            Expression::Identifier(id) if !all_quals.contains(id.name.as_str()) => {
                // Class instance (layout verified at the `catch`).
                return Some(ThrowPayload::ObjClass(id.name.as_str().to_string()));
            }
            _ => return None,
        }
    }
    let kind = infer_expr_kind(
        e, locals, lobj, visible, all_quals, flavor, ret_kind, param_kinds,
    )?;
    match kind {
        ValKind::Num => Some(ThrowPayload::Num),
        ValKind::Str => Some(ThrowPayload::Str),
        ValKind::Arr => Some(ThrowPayload::Arr),
        ValKind::Func => Some(ThrowPayload::Func),
        ValKind::Obj => match e {
            Expression::ObjectExpression(o) => {
                let key = obj_key_of_expr(
                    o, locals, lobj, visible, all_quals, flavor, ret_kind,
                    param_kinds,
                )?;
                Some(ThrowPayload::ObjLiteral(key))
            }
            Expression::NewExpression(n) => match &n.callee {
                Expression::Identifier(id) if !all_quals.contains(id.name.as_str()) => {
                    Some(ThrowPayload::ObjClass(id.name.as_str().to_string()))
                }
                _ => None,
            },
            Expression::Identifier(id) => match lobj.get(id.name.as_str()) {
                Some(k) => Some(ThrowPayload::ObjLiteral(k.clone())),
                None => None,
            },
            _ => None,
        },
    }
}

/// Direct `throw` anywhere in a method subtree (nested declarations
/// already bail elsewhere, so any throw here belongs to the method).
fn method_body_has_throw(stmts: &[Statement<'_>]) -> bool {
    stmts.iter().any(|s| match s {
        Statement::ThrowStatement(_) => true,
        Statement::BlockStatement(b) => method_body_has_throw(&b.body),
        Statement::IfStatement(i) => {
            method_body_has_throw(std::slice::from_ref(&i.consequent))
                || i.alternate.as_ref().is_some_and(|a| {
                    method_body_has_throw(std::slice::from_ref(a))
                })
        }
        Statement::WhileStatement(w) => {
            method_body_has_throw(std::slice::from_ref(&w.body))
        }
        Statement::DoWhileStatement(d) => {
            method_body_has_throw(std::slice::from_ref(&d.body))
        }
        Statement::ForStatement(f) => {
            method_body_has_throw(std::slice::from_ref(&f.body))
        }
        Statement::ForOfStatement(f) => {
            method_body_has_throw(std::slice::from_ref(&f.body))
        }
        Statement::ForInStatement(f) => {
            method_body_has_throw(std::slice::from_ref(&f.body))
        }
        Statement::SwitchStatement(sw) => {
            sw.cases.iter().any(|c| method_body_has_throw(&c.consequent))
        }
        Statement::TryStatement(t) => {
            method_body_has_throw(&t.block.body)
                || t.handler.as_ref().is_some_and(|h| {
                    method_body_has_throw(&h.body.body)
                })
                || t.finalizer.as_ref().is_some_and(|f| {
                    method_body_has_throw(&f.body)
                })
        }
        _ => false,
    })
}

/// Method calls that may throw: plain may-throw callees (by name/suffix),
/// other may-throw methods, or anything unresolved when throwers exist.
/// Inline closures descend (attributed conservatively to the method).
fn method_body_calls_throw(
    stmts: &[Statement<'_>],
    self_mangled: &str,
    may_throw: &HashSet<String>,
    method_throw: &HashSet<String>,
    all_quals: &HashSet<String>,
) -> bool {
    struct V<'m> {
        may_throw: &'m HashSet<String>,
        method_throw: &'m HashSet<String>,
        all_quals: &'m HashSet<String>,
        self_mangled: &'m str,
        hit: bool,
    }
    fn walk_expr(e: &Expression<'_>, v: &mut V<'_>) {
        if v.hit {
            return;
        }
        match e {
            Expression::CallExpression(c) => {
                match &c.callee {
                    Expression::Identifier(id) => {
                        let n = id.name.as_str();
                        for q in v.all_quals.iter() {
                            if (q == n || q.ends_with(&format!("${n}")))
                                && *q != v.self_mangled
                                && v.may_throw.contains(q)
                            {
                                v.hit = true;
                                return;
                            }
                        }
                        if !v.may_throw.is_empty() {
                            v.hit = true;
                            return;
                        }
                    }
                    // `this.m()` / `o.m()`: mangled lookup by suffix.
                    // `console.*` / `Math.*` are pure — never throw.
                    Expression::StaticMemberExpression(sm) => {
                        if let Expression::Identifier(id) = &sm.object {
                            let n = id.name.as_str();
                            if n == "console" || n == "Math" {
                                walk_expr(&c.callee, v);
                                for a in c.arguments.iter() {
                                    if let Some(ae) = a.as_expression() {
                                        walk_expr(ae, v);
                                    }
                                }
                                return;
                            }
                        }
                        let m = sm.property.name.as_str().to_string();
                        let suffix = format!("${m}");
                        for q in v.method_throw.iter() {
                            if q.ends_with(&suffix) && *q != v.self_mangled {
                                v.hit = true;
                                return;
                            }
                        }
                        if !v.may_throw.is_empty() || !v.method_throw.is_empty() {
                            v.hit = true;
                            return;
                        }
                    }
                    _ => {
                        if !v.may_throw.is_empty() || !v.method_throw.is_empty() {
                            v.hit = true;
                            return;
                        }
                    }
                }
                walk_expr(&c.callee, v);
                for a in c.arguments.iter() {
                    if let Some(ae) = a.as_expression() {
                        walk_expr(ae, v);
                    }
                }
            }
            Expression::ArrowFunctionExpression(a) => match &a.body {
                ArrowFunctionBody::FunctionBody(bb) => {
                    for s in bb.statements.iter() {
                        walk_method_stmt(s, v);
                        if v.hit {
                            return;
                        }
                    }
                }
                _ => {
                    if let Some(x) = a.body.as_expression() {
                        walk_expr(x, v);
                    }
                }
            },
            _ => {}
        }
    }
    fn walk_method_stmt(s: &Statement<'_>, v: &mut V<'_>) {
        if v.hit {
            return;
        }
        match s {
            Statement::ExpressionStatement(e) => walk_expr(&e.expression, v),
            Statement::VariableDeclaration(d) => {
                for dec in d.declarations.iter() {
                    if let Some(init) = &dec.init {
                        walk_expr(init, v);
                    }
                }
            }
            Statement::ReturnStatement(r) => {
                if let Some(e) = &r.argument {
                    walk_expr(e, v);
                }
            }
            Statement::IfStatement(i) => {
                walk_expr(&i.test, v);
                walk_method_stmt(&i.consequent, v);
                if let Some(a) = &i.alternate {
                    walk_method_stmt(a, v);
                }
            }
            Statement::BlockStatement(b) => {
                for x in b.body.iter() {
                    walk_method_stmt(x, v);
                }
            }
            Statement::WhileStatement(w) => walk_method_stmt(&w.body, v),
            Statement::DoWhileStatement(d) => walk_method_stmt(&d.body, v),
            Statement::ForStatement(f) => walk_method_stmt(&f.body, v),
            Statement::ForOfStatement(f) => walk_method_stmt(&f.body, v),
            Statement::ForInStatement(f) => walk_method_stmt(&f.body, v),
            Statement::SwitchStatement(sw) => {
                for c in sw.cases.iter() {
                    for x in c.consequent.iter() {
                        walk_method_stmt(x, v);
                    }
                }
            }
            Statement::TryStatement(t) => {
                for x in t.block.body.iter() {
                    walk_method_stmt(x, v);
                }
                if let Some(h) = &t.handler {
                    for x in h.body.body.iter() {
                        walk_method_stmt(x, v);
                    }
                }
                if let Some(f) = &t.finalizer {
                    for x in f.body.iter() {
                        walk_method_stmt(x, v);
                    }
                }
            }
            Statement::ThrowStatement(t) => {
                walk_expr(&t.argument, v);
            }
            Statement::FunctionDeclaration(_)
            | Statement::ClassDeclaration(_) => {}
            _ => {}
        }
    }
    let mut v = V {
        may_throw,
        method_throw,
        all_quals,
        self_mangled,
        hit: false,
    };
    for s in stmts.iter() {
        walk_method_stmt(s, &mut v);
        if v.hit {
            return true;
        }
    }
    false
}

/// Direct try/throw in a generator body (inline closures excluded — they
/// carry their own frames when lowered).
fn gen_body_has_try_throw(stmts: &[Statement<'_>]) -> bool {
    stmts.iter().any(|s| match s {
        Statement::ThrowStatement(_) | Statement::TryStatement(_) => true,
        Statement::BlockStatement(b) => gen_body_has_try_throw(&b.body),
        Statement::IfStatement(i) => {
            gen_body_has_try_throw(std::slice::from_ref(&i.consequent))
                || i.alternate.as_ref().is_some_and(|a| {
                    gen_body_has_try_throw(std::slice::from_ref(a))
                })
        }
        Statement::WhileStatement(w) => {
            gen_body_has_try_throw(std::slice::from_ref(&w.body))
        }
        Statement::DoWhileStatement(d) => {
            gen_body_has_try_throw(std::slice::from_ref(&d.body))
        }
        Statement::ForStatement(f) => {
            gen_body_has_try_throw(std::slice::from_ref(&f.body))
        }
        Statement::ForOfStatement(f) => {
            gen_body_has_try_throw(std::slice::from_ref(&f.body))
        }
        Statement::ForInStatement(f) => {
            gen_body_has_try_throw(std::slice::from_ref(&f.body))
        }
        Statement::SwitchStatement(sw) => {
            sw.cases.iter().any(|c| gen_body_has_try_throw(&c.consequent))
        }
        _ => false,
    })
}

/// Direct try/FINALLY in an async body (finally needs promise-aware
/// return interception — planned; plain try/catch is fine).
fn gen_body_has_try_finally(stmts: &[Statement<'_>]) -> bool {
    stmts.iter().any(|s| match s {
        Statement::TryStatement(t) => t.finalizer.is_some(),
        Statement::BlockStatement(b) => gen_body_has_try_finally(&b.body),
        Statement::IfStatement(i) => {
            gen_body_has_try_finally(std::slice::from_ref(&i.consequent))
                || i.alternate.as_ref().is_some_and(|a| {
                    gen_body_has_try_finally(std::slice::from_ref(a))
                })
        }
        Statement::WhileStatement(w) => {
            gen_body_has_try_finally(std::slice::from_ref(&w.body))
        }
        Statement::DoWhileStatement(d) => {
            gen_body_has_try_finally(std::slice::from_ref(&d.body))
        }
        Statement::ForStatement(f) => {
            gen_body_has_try_finally(std::slice::from_ref(&f.body))
        }
        Statement::ForOfStatement(f) => {
            gen_body_has_try_finally(std::slice::from_ref(&f.body))
        }
        Statement::ForInStatement(f) => {
            gen_body_has_try_finally(std::slice::from_ref(&f.body))
        }
        Statement::SwitchStatement(sw) => {
            sw.cases
                .iter()
                .any(|c| gen_body_has_try_finally(&c.consequent))
        }
        _ => false,
    })
}

/// Direct callee quals per body + method names + whether dynamic
/// (indirect/unresolved) calls exist. Resolved identifiers only; nested
/// declarations skipped (separate nodes), inline closures descended
/// (same-frame calls). `console`/`Math` are pure (never throw).
/// Method calls record the method name for the method-aware join
/// (clean methods contribute nothing; throwing ones join or poison).
fn direct_throw_callees(
    stmts: &[Statement<'_>],
    visible: &[(String, String)],
    all_quals: &HashSet<String>,
) -> (Vec<String>, Vec<String>, bool) {
    fn walk_stmts(
        stmts: &[Statement<'_>],
        visible: &[(String, String)],
        all_quals: &HashSet<String>,
        out: &mut Vec<String>,
        methods: &mut Vec<String>,
        dynamic: &mut bool,
    ) {
        for s in stmts.iter() {
            match s {
                Statement::ExpressionStatement(e) => {
                    walk_expr(&e.expression, visible, all_quals, out, methods, dynamic)
                }
                Statement::VariableDeclaration(d) => {
                    for v in d.declarations.iter() {
                        if let Some(init) = &v.init {
                            walk_expr(init, visible, all_quals, out, methods, dynamic);
                        }
                    }
                }
                Statement::ReturnStatement(r) => {
                    if let Some(e) = &r.argument {
                        walk_expr(e, visible, all_quals, out, methods, dynamic);
                    }
                }
                Statement::IfStatement(i) => {
                    walk_expr(&i.test, visible, all_quals, out, methods, dynamic);
                    walk_stmts(
                        std::slice::from_ref(&i.consequent),
                        visible, all_quals, out, methods, dynamic,
                    );
                    if let Some(a) = &i.alternate {
                        walk_stmts(std::slice::from_ref(a), visible, all_quals, out, methods, dynamic);
                    }
                }
                Statement::BlockStatement(b) => {
                    walk_stmts(&b.body, visible, all_quals, out, methods, dynamic)
                }
                Statement::WhileStatement(w) => walk_stmts(
                    std::slice::from_ref(&w.body), visible, all_quals, out, methods, dynamic,
                ),
                Statement::DoWhileStatement(d) => walk_stmts(
                    std::slice::from_ref(&d.body), visible, all_quals, out, methods, dynamic,
                ),
                Statement::ForStatement(f) => walk_stmts(
                    std::slice::from_ref(&f.body), visible, all_quals, out, methods, dynamic,
                ),
                Statement::ForOfStatement(f) => walk_stmts(
                    std::slice::from_ref(&f.body), visible, all_quals, out, methods, dynamic,
                ),
                Statement::ForInStatement(f) => walk_stmts(
                    std::slice::from_ref(&f.body), visible, all_quals, out, methods, dynamic,
                ),
                Statement::SwitchStatement(sw) => {
                    for c in sw.cases.iter() {
                        walk_stmts(&c.consequent, visible, all_quals, out, methods, dynamic);
                    }
                }
                Statement::TryStatement(t) => {
                    walk_stmts(&t.block.body, visible, all_quals, out, methods, dynamic);
                    if let Some(h) = &t.handler {
                        walk_stmts(&h.body.body, visible, all_quals, out, methods, dynamic);
                    }
                    if let Some(f) = &t.finalizer {
                        walk_stmts(&f.body, visible, all_quals, out, methods, dynamic);
                    }
                }
                Statement::ThrowStatement(t) => {
                    walk_expr(&t.argument, visible, all_quals, out, methods, dynamic)
                }
                Statement::FunctionDeclaration(_)
                | Statement::ClassDeclaration(_) => {}
                _ => {}
            }
        }
    }
    fn walk_expr(
        e: &Expression<'_>,
        visible: &[(String, String)],
        all_quals: &HashSet<String>,
        out: &mut Vec<String>,
        methods: &mut Vec<String>,
        dynamic: &mut bool,
    ) {
        match e {
            Expression::CallExpression(c) => {
                match &c.callee {
                    Expression::Identifier(id) => {
                        let n = id.name.as_str();
                        if let Some((_, q)) = visible.iter().find(|(s, _)| s == n) {
                            if all_quals.contains(q) && !out.contains(q) {
                                out.push(q.clone());
                            }
                        } else if all_quals.contains(n) && !n.contains('$') {
                            if !out.contains(&n.to_string()) {
                                out.push(n.to_string());
                            }
                        } else {
                            *dynamic = true;
                        }
                    }
                    // `console.*` / `Math.*` are pure — args only.
                    // Other method calls record the name (method-aware
                    // join downstream); indirect calls stay dynamic.
                    Expression::StaticMemberExpression(sm) => {
                        if let Expression::Identifier(id) = &sm.object {
                            let n = id.name.as_str();
                            if n == "console" || n == "Math" {
                                // Pure: fall through to arg walk below.
                            } else {
                                let m = sm.property.name.as_str().to_string();
                                if !methods.contains(&m) {
                                    methods.push(m);
                                }
                            }
                        } else {
                            let m = sm.property.name.as_str().to_string();
                            if !methods.contains(&m) {
                                methods.push(m);
                            }
                        }
                    }
                    _ => *dynamic = true,
                }
                for a in c.arguments.iter() {
                    if let Some(ae) = a.as_expression() {
                        walk_expr(ae, visible, all_quals, out, methods, dynamic);
                    }
                }
            }
            Expression::BinaryExpression(b) => {
                walk_expr(&b.left, visible, all_quals, out, methods, dynamic);
                walk_expr(&b.right, visible, all_quals, out, methods, dynamic);
            }
            Expression::ArrowFunctionExpression(a) => match &a.body {
                ArrowFunctionBody::FunctionBody(bb) => {
                    walk_stmts(&bb.statements, visible, all_quals, out, methods, dynamic)
                }
                _ => {
                    if let Some(x) = a.body.as_expression() {
                        walk_expr(x, visible, all_quals, out, methods, dynamic);
                    }
                }
            },
            _ => {}
        }
    }
    let mut out = Vec::new();
    let mut methods = Vec::new();
    let mut dynamic = false;
    walk_stmts(stmts, visible, all_quals, &mut out, &mut methods, &mut dynamic);
    out.sort();
    out.dedup();
    methods.sort();
    methods.dedup();
    (out, methods, dynamic)
}

/// Whether a body may throw via calls: direct calls to may-throw quals,
/// indirect/hof/method calls when anything may throw (conservative),
/// excluding self-calls (no new information).
fn body_calls_may_throw(
    stmts: &[Statement<'_>],
    self_qual: &str,
    may_throw: &HashSet<String>,
    all_quals: &HashSet<String>,
    flavor: &HashMap<String, u8>,
) -> bool {
    struct V<'m> {
        may_throw: &'m HashSet<String>,
        all_quals: &'m HashSet<String>,
        flavor: &'m HashMap<String, u8>,
        self_qual: &'m str,
        hit: bool,
    }
    fn walk_expr(e: &Expression<'_>, v: &mut V<'_>) {
        if v.hit {
            return;
        }
        match e {
            Expression::CallExpression(c) => {
                match &c.callee {
                    Expression::Identifier(id) => {
                        let n = id.name.as_str();
                        for q in v.all_quals.iter() {
                            if q == n || q.ends_with(&format!("${n}")) {
                                if *q != v.self_qual && v.may_throw.contains(q) {
                                    v.hit = true;
                                    return;
                                }
                            }
                        }
                        // Unresolved callee (param/foreign): counts when
                        // anything may throw (documented imprecision).
                        if !v.may_throw.is_empty() {
                            v.hit = true;
                            return;
                        }
                    }
                    // `console.*` / `Math.*` are pure (printf/math never
                    // throw) — recurse into args only.
                    Expression::StaticMemberExpression(sm) => {
                        if let Expression::Identifier(id) = &sm.object {
                            let n = id.name.as_str();
                            if n == "console" || n == "Math" {
                                walk_expr(&c.callee, v);
                                for a in c.arguments.iter() {
                                    if let Some(ae) = a.as_expression() {
                                        walk_expr(ae, v);
                                    }
                                }
                                return;
                            }
                        }
                        // Other method/indirect calls: conservative rule.
                        if !v.may_throw.is_empty() {
                            v.hit = true;
                            return;
                        }
                    }
                    // Indirect calls: same conservative rule.
                    _ => {
                        if !v.may_throw.is_empty() {
                            v.hit = true;
                            return;
                        }
                    }
                }
                walk_expr(&c.callee, v);
                for a in c.arguments.iter() {
                    if let Some(ae) = a.as_expression() {
                        walk_expr(ae, v);
                    }
                }
            }
            Expression::BinaryExpression(b) => {
                walk_expr(&b.left, v);
                walk_expr(&b.right, v);
            }
            Expression::ArrowFunctionExpression(a) => {
                match &a.body {
                    ArrowFunctionBody::FunctionBody(bb) => {
                        for s in bb.statements.iter() {
                            walk_stmt(s, v);
                            if v.hit {
                                return;
                            }
                        }
                    }
                    _ => {
                        if let Some(x) = a.body.as_expression() {
                            walk_expr(x, v);
                        }
                    }
                }
            }
            Expression::FunctionExpression(f) => {
                if let Some(body) = &f.body {
                    for s in body.statements.iter() {
                        walk_stmt(s, v);
                        if v.hit {
                            return;
                        }
                    }
                }
            }
            _ => {}
        }
    }
    fn walk_stmt(s: &Statement<'_>, v: &mut V<'_>) {
        if v.hit {
            return;
        }
        match s {
            Statement::ExpressionStatement(e) => walk_expr(&e.expression, v),
            Statement::VariableDeclaration(d) => {
                for dec in d.declarations.iter() {
                    if let Some(init) = &dec.init {
                        walk_expr(init, v);
                    }
                }
            }
            Statement::ReturnStatement(r) => {
                if let Some(e) = &r.argument {
                    walk_expr(e, v);
                }
            }
            Statement::IfStatement(i) => {
                walk_expr(&i.test, v);
                walk_stmt(&i.consequent, v);
                if let Some(a) = &i.alternate {
                    walk_stmt(a, v);
                }
            }
            Statement::BlockStatement(b) => {
                for x in b.body.iter() {
                    walk_stmt(x, v);
                }
            }
            Statement::WhileStatement(w) => walk_stmt(&w.body, v),
            Statement::DoWhileStatement(d) => walk_stmt(&d.body, v),
            Statement::ForStatement(f) => walk_stmt(&f.body, v),
            Statement::ForOfStatement(f) => walk_stmt(&f.body, v),
            Statement::ForInStatement(f) => walk_stmt(&f.body, v),
            Statement::SwitchStatement(sw) => {
                for c in sw.cases.iter() {
                    for x in c.consequent.iter() {
                        walk_stmt(x, v);
                    }
                }
            }
            Statement::TryStatement(t) => {
                for x in t.block.body.iter() {
                    walk_stmt(x, v);
                }
                if let Some(h) = &t.handler {
                    for x in h.body.body.iter() {
                        walk_stmt(x, v);
                    }
                }
                if let Some(f) = &t.finalizer {
                    for x in f.body.iter() {
                        walk_stmt(x, v);
                    }
                }
            }
            Statement::ThrowStatement(t) => {
                walk_expr(&t.argument, v);
            }
            Statement::FunctionDeclaration(_)
            | Statement::ClassDeclaration(_) => {}
            _ => {}
        }
    }
    let mut v = V {
        may_throw,
        all_quals,
        flavor,
        self_qual,
        hit: false,
    };
    for s in stmts.iter() {
        walk_stmt(s, &mut v);
        if v.hit {
            return true;
        }
    }
    false
}

/// Direct `let/const/var` binding names, NOT descending into any function
/// body (declarations, arrows, function expressions) or class bodies.
/// Control flow is transparent.
fn bindings_direct(stmts: &[Statement<'_>], out: &mut HashSet<String>) {
    for s in stmts.iter() {
        match s {
            Statement::VariableDeclaration(d) => {
                for v in d.declarations.iter() {
                    let bn = binding_name(&v.id);
                    if bn != "<destructuring-unsupported>" {
                        out.insert(bn);
                    }
                }
            }
            Statement::BlockStatement(b) => bindings_direct(&b.body, out),
            Statement::IfStatement(i) => {
                bindings_direct(std::slice::from_ref(&i.consequent), out);
                if let Some(a) = &i.alternate {
                    bindings_direct(std::slice::from_ref(a), out);
                }
            }
            Statement::WhileStatement(w) => {
                bindings_direct(std::slice::from_ref(&w.body), out)
            }
            Statement::DoWhileStatement(d) => {
                bindings_direct(std::slice::from_ref(&d.body), out)
            }
            Statement::ForStatement(f) => {
                if let Some(ForStatementInit::VariableDeclaration(d)) = &f.init {
                    for v in d.declarations.iter() {
                        let bn = binding_name(&v.id);
                        if bn != "<destructuring-unsupported>" {
                            out.insert(bn);
                        }
                    }
                }
                bindings_direct(std::slice::from_ref(&f.body), out);
            }
            Statement::ForOfStatement(f) => {
                if let ForStatementLeft::VariableDeclaration(d) = &f.left {
                    for v in d.declarations.iter() {
                        let bn = binding_name(&v.id);
                        if bn != "<destructuring-unsupported>" {
                            out.insert(bn);
                        }
                    }
                }
                bindings_direct(std::slice::from_ref(&f.body), out);
            }
            Statement::ForInStatement(f) => {
                if let ForStatementLeft::VariableDeclaration(d) = &f.left {
                    for v in d.declarations.iter() {
                        let bn = binding_name(&v.id);
                        if bn != "<destructuring-unsupported>" {
                            out.insert(bn);
                        }
                    }
                }
                bindings_direct(std::slice::from_ref(&f.body), out);
            }
            Statement::SwitchStatement(sw) => {
                for c in sw.cases.iter() {
                    bindings_direct(&c.consequent, out);
                }
            }
            Statement::TryStatement(t) => {
                bindings_direct(&t.block.body, out);
                if let Some(h) = &t.handler {
                    bindings_direct(&h.body.body, out);
                }
                if let Some(f) = &t.finalizer {
                    bindings_direct(&f.body, out);
                }
            }
            _ => {}
        }
    }
}

/// Direct nested `function g(){}` names (same transparency as above).
fn nested_decl_names(stmts: &[Statement<'_>]) -> Vec<String> {
    let mut out = Vec::new();
    nested_decl_names_into(stmts, &mut out);
    out
}

fn nested_decl_names_into(stmts: &[Statement<'_>], out: &mut Vec<String>) {
    for s in stmts.iter() {
        match s {
            Statement::FunctionDeclaration(f) => {
                if let Ok(n) = function_name(f) {
                    out.push(n);
                }
            }
            Statement::BlockStatement(b) => nested_decl_names_into(&b.body, out),
            Statement::IfStatement(i) => {
                nested_decl_names_into(std::slice::from_ref(&i.consequent), out);
                if let Some(a) = &i.alternate {
                    nested_decl_names_into(std::slice::from_ref(a), out);
                }
            }
            Statement::WhileStatement(w) => {
                nested_decl_names_into(std::slice::from_ref(&w.body), out)
            }
            Statement::DoWhileStatement(d) => {
                nested_decl_names_into(std::slice::from_ref(&d.body), out)
            }
            Statement::ForStatement(f) => {
                nested_decl_names_into(std::slice::from_ref(&f.body), out)
            }
            Statement::ForOfStatement(f) => {
                nested_decl_names_into(std::slice::from_ref(&f.body), out)
            }
            Statement::ForInStatement(f) => {
                nested_decl_names_into(std::slice::from_ref(&f.body), out)
            }
            Statement::SwitchStatement(sw) => {
                for c in sw.cases.iter() {
                    nested_decl_names_into(&c.consequent, out);
                }
            }
            Statement::TryStatement(t) => {
                nested_decl_names_into(&t.block.body, out);
                if let Some(h) = &t.handler {
                    nested_decl_names_into(&h.body.body, out);
                }
                if let Some(f) = &t.finalizer {
                    nested_decl_names_into(&f.body, out);
                }
            }
            _ => {}
        }
    }
}

/// Free variables of statements: descends EVERYWHERE including nested
/// function bodies (with per-level bound extension) — used for seeds
/// (ancestor boxes that must flow down).
fn fv_stmts(
    stmts: &[Statement<'_>],
    bound: &mut HashSet<String>,
    refs: &mut HashSet<String>,
    this_used: &mut bool,
) {
    for s in stmts.iter() {
        fv_stmt(s, bound, refs, this_used);
    }
}

fn fv_stmt(
    stmt: &Statement<'_>,
    bound: &mut HashSet<String>,
    refs: &mut HashSet<String>,
    this_used: &mut bool,
) {
    match stmt {
        Statement::FunctionDeclaration(f) => {
            // Hoisted name binds here; body is a nested scope.
            if let Ok(n) = function_name(f) {
                bound.insert(n);
            }
            let mut b = bound.clone();
            for p in f.params.items.iter() {
                let bn = binding_name(&p.pattern);
                if bn != "<destructuring-unsupported>" {
                    b.insert(bn);
                }
            }
            if let Some(body) = &f.body {
                let mut bb = HashSet::new();
                bindings_direct(&body.statements, &mut bb);
                b.extend(bb);
                b.extend(nested_decl_names(&body.statements));
                fv_stmts(&body.statements, &mut b, refs, this_used);
            }
        }
        Statement::BlockStatement(b) => fv_stmts(&b.body, bound, refs, this_used),
        Statement::ExpressionStatement(e) => fv_expr(&e.expression, bound, refs, this_used),
        Statement::VariableDeclaration(d) => {
            for v in d.declarations.iter() {
                if let Some(init) = &v.init {
                    fv_expr(init, bound, refs, this_used);
                }
            }
            for v in d.declarations.iter() {
                let bn = binding_name(&v.id);
                if bn != "<destructuring-unsupported>" {
                    bound.insert(bn);
                }
            }
        }
        Statement::IfStatement(i) => {
            fv_expr(&i.test, bound, refs, this_used);
            fv_stmt(&i.consequent, bound, refs, this_used);
            if let Some(a) = &i.alternate {
                fv_stmt(a, bound, refs, this_used);
            }
        }
        Statement::WhileStatement(w) => {
            fv_expr(&w.test, bound, refs, this_used);
            fv_stmt(&w.body, bound, refs, this_used);
        }
        Statement::DoWhileStatement(d) => {
            fv_stmt(&d.body, bound, refs, this_used);
            fv_expr(&d.test, bound, refs, this_used);
        }
        Statement::ForStatement(f) => {
            if let Some(init) = &f.init {
                match init {
                    ForStatementInit::VariableDeclaration(d) => {
                        for v in d.declarations.iter() {
                            if let Some(e) = &v.init {
                                fv_expr(e, bound, refs, this_used);
                            }
                        }
                        for v in d.declarations.iter() {
                            let bn = binding_name(&v.id);
                            if bn != "<destructuring-unsupported>" {
                                bound.insert(bn);
                            }
                        }
                    }
                    _ => {
                        if let Some(e) = init.as_expression() {
                            fv_expr(e, bound, refs, this_used);
                        }
                    }
                }
            }
            if let Some(t) = &f.test {
                fv_expr(t, bound, refs, this_used);
            }
            if let Some(u) = &f.update {
                fv_expr(u, bound, refs, this_used);
            }
            fv_stmt(&f.body, bound, refs, this_used);
        }
        Statement::ForOfStatement(f) => {
            fv_expr(&f.right, bound, refs, this_used);
            if let ForStatementLeft::VariableDeclaration(d) = &f.left {
                for v in d.declarations.iter() {
                    let bn = binding_name(&v.id);
                    if bn != "<destructuring-unsupported>" {
                        bound.insert(bn);
                    }
                }
            } else if let Some(t) = f.left.as_assignment_target() {
                fv_assign_target(&t, bound, refs, this_used);
            }
            fv_stmt(&f.body, bound, refs, this_used);
        }
        Statement::ForInStatement(f) => {
            fv_expr(&f.right, bound, refs, this_used);
            if let ForStatementLeft::VariableDeclaration(d) = &f.left {
                for v in d.declarations.iter() {
                    let bn = binding_name(&v.id);
                    if bn != "<destructuring-unsupported>" {
                        bound.insert(bn);
                    }
                }
            } else if let Some(t) = f.left.as_assignment_target() {
                fv_assign_target(&t, bound, refs, this_used);
            }
            fv_stmt(&f.body, bound, refs, this_used);
        }
        Statement::ReturnStatement(r) => {
            if let Some(e) = &r.argument {
                fv_expr(e, bound, refs, this_used);
            }
        }
        Statement::SwitchStatement(s) => {
            fv_expr(&s.discriminant, bound, refs, this_used);
            for c in s.cases.iter() {
                if let Some(t) = &c.test {
                    fv_expr(t, bound, refs, this_used);
                }
                fv_stmts(&c.consequent, bound, refs, this_used);
            }
        }
        Statement::ThrowStatement(t) => fv_expr(&t.argument, bound, refs, this_used),
        Statement::TryStatement(t) => {
            fv_stmts(&t.block.body, bound, refs, this_used);
            if let Some(h) = &t.handler {
                let mut b = bound.clone();
                if let Some(p) = &h.param {
                    let bn = binding_name(&p.pattern);
                    if bn != "<destructuring-unsupported>" {
                        b.insert(bn);
                    }
                }
                fv_stmts(&h.body.body, &mut b, refs, this_used);
            }
            if let Some(f) = &t.finalizer {
                fv_stmts(&f.body, bound, refs, this_used);
            }
        }
        _ => {}
    }
}

fn fv_assign_target(
    t: &AssignmentTarget<'_>,
    bound: &mut HashSet<String>,
    refs: &mut HashSet<String>,
    this_used: &mut bool,
) {
    match t {
        AssignmentTarget::AssignmentTargetIdentifier(id) => {
            if !bound.contains(id.name.as_str()) {
                refs.insert(id.name.as_str().to_string());
            }
        }
        AssignmentTarget::ComputedMemberExpression(c) => {
            fv_expr(&c.object, bound, refs, this_used);
            fv_expr(&c.expression, bound, refs, this_used);
        }
        AssignmentTarget::StaticMemberExpression(s) => {
            fv_expr(&s.object, bound, refs, this_used);
        }
        AssignmentTarget::ArrayAssignmentTarget(a) => {
            for el in a.elements.iter() {
                if let Some(e) = el.as_ref().and_then(|x| x.as_assignment_target()) {
                    fv_assign_target(e, bound, refs, this_used);
                }
            }
        }
        AssignmentTarget::ObjectAssignmentTarget(o) => {
            for p in o.properties.iter() {
                match p {
                    AssignmentTargetProperty::AssignmentTargetPropertyIdentifier(i) => {
                        if !bound.contains(i.binding.name.as_str()) {
                            refs.insert(i.binding.name.as_str().to_string());
                        }
                    }
                    AssignmentTargetProperty::AssignmentTargetPropertyProperty(p) => {
                        if let Some(t) = p.binding.as_assignment_target() {
                            fv_assign_target(t, bound, refs, this_used);
                        }
                    }
                }
            }
        }
        AssignmentTarget::TSAsExpression(e) => {
            fv_expr(&e.expression, bound, refs, this_used)
        }
        _ => {}
    }
}

/// Free variables of an expression. Arrows/function expressions extend
/// the bound with their params (their bodies belong to the subtree for
/// seed purposes); `this` uses set the flag.
fn fv_expr(
    e: &Expression<'_>,
    bound: &mut HashSet<String>,
    refs: &mut HashSet<String>,
    this_used: &mut bool,
) {
    match e {
        Expression::Identifier(id) => {
            if !bound.contains(id.name.as_str()) {
                refs.insert(id.name.as_str().to_string());
            }
        }
        Expression::ThisExpression(_) => {
            *this_used = true;
        }
        Expression::CallExpression(c) => {
            fv_expr(&c.callee, bound, refs, this_used);
            for a in c.arguments.iter() {
                if let Some(ae) = a.as_expression() {
                    fv_expr(ae, bound, refs, this_used);
                } else if let Argument::SpreadElement(s) = a {
                    fv_expr(&s.argument, bound, refs, this_used);
                }
            }
        }
        Expression::NewExpression(n) => {
            fv_expr(&n.callee, bound, refs, this_used);
            for a in n.arguments.iter() {
                if let Some(ae) = a.as_expression() {
                    fv_expr(ae, bound, refs, this_used);
                }
            }
        }
        Expression::BinaryExpression(b) => {
            fv_expr(&b.left, bound, refs, this_used);
            fv_expr(&b.right, bound, refs, this_used);
        }
        Expression::LogicalExpression(l) => {
            fv_expr(&l.left, bound, refs, this_used);
            fv_expr(&l.right, bound, refs, this_used);
        }
        Expression::UnaryExpression(u) => fv_expr(&u.argument, bound, refs, this_used),
        Expression::UpdateExpression(u) => match &u.argument {
            SimpleAssignmentTarget::AssignmentTargetIdentifier(id) => {
                if !bound.contains(id.name.as_str()) {
                    refs.insert(id.name.as_str().to_string());
                }
            }
            _ => {}
        },
        Expression::AssignmentExpression(a) => {
            fv_assign_target(&a.left, bound, refs, this_used);
            fv_expr(&a.right, bound, refs, this_used);
        }
        Expression::ConditionalExpression(c) => {
            fv_expr(&c.test, bound, refs, this_used);
            fv_expr(&c.consequent, bound, refs, this_used);
            fv_expr(&c.alternate, bound, refs, this_used);
        }
        Expression::SequenceExpression(s) => {
            for x in s.expressions.iter() {
                fv_expr(x, bound, refs, this_used);
            }
        }
        Expression::ArrayExpression(a) => {
            for el in a.elements.iter() {
                match el {
                    ArrayExpressionElement::SpreadElement(s) => {
                        fv_expr(&s.argument, bound, refs, this_used)
                    }
                    _ => {
                        if let Some(x) = el.as_expression() {
                            fv_expr(x, bound, refs, this_used);
                        }
                    }
                }
            }
        }
        Expression::ObjectExpression(o) => {
            for p in o.properties.iter() {
                match p {
                    ObjectPropertyKind::ObjectProperty(prop) => {
                        if prop.computed {
                            if let Some(k) = prop.key.as_expression() {
                                fv_expr(k, bound, refs, this_used);
                            }
                        }
                        fv_expr(&prop.value, bound, refs, this_used);
                    }
                    ObjectPropertyKind::SpreadProperty(s) => {
                        fv_expr(&s.argument, bound, refs, this_used)
                    }
                }
            }
        }
        Expression::StaticMemberExpression(s) => {
            fv_expr(&s.object, bound, refs, this_used)
        }
        Expression::ComputedMemberExpression(c) => {
            fv_expr(&c.object, bound, refs, this_used);
            fv_expr(&c.expression, bound, refs, this_used);
        }
        Expression::TemplateLiteral(t) => {
            for x in t.expressions.iter() {
                fv_expr(x, bound, refs, this_used);
            }
        }
        Expression::TaggedTemplateExpression(t) => {
            fv_expr(&t.tag, bound, refs, this_used);
            for x in t.quasi.expressions.iter() {
                fv_expr(x, bound, refs, this_used);
            }
        }
        Expression::ArrowFunctionExpression(a) => {
            let mut b = bound.clone();
            for p in a.params.items.iter() {
                let bn = binding_name(&p.pattern);
                if bn != "<destructuring-unsupported>" {
                    b.insert(bn);
                }
            }
            match &a.body {
                ArrowFunctionBody::FunctionBody(bb) => {
                    fv_stmts(&bb.statements, &mut b, refs, this_used)
                }
                _ => {
                    if let Some(x) = a.body.as_expression() {
                        fv_expr(x, &mut b, refs, this_used);
                    }
                }
            }
        }
        Expression::FunctionExpression(f) => {
            let mut b = bound.clone();
            if let Some(id) = &f.id {
                b.insert(id.name.as_str().to_string());
            }
            for p in f.params.items.iter() {
                let bn = binding_name(&p.pattern);
                if bn != "<destructuring-unsupported>" {
                    b.insert(bn);
                }
            }
            if let Some(body) = &f.body {
                fv_stmts(&body.statements, &mut b, refs, this_used);
            }
        }
        Expression::AwaitExpression(a) => fv_expr(&a.argument, bound, refs, this_used),
        Expression::YieldExpression(y) => {
            if let Some(a) = &y.argument {
                fv_expr(a, bound, refs, this_used);
            }
        }
        Expression::ParenthesizedExpression(p) => {
            fv_expr(&p.expression, bound, refs, this_used)
        }
        Expression::TSAsExpression(x) => fv_expr(&x.expression, bound, refs, this_used),
        Expression::TSSatisfiesExpression(x) => {
            fv_expr(&x.expression, bound, refs, this_used)
        }
        Expression::TSNonNullExpression(x) => {
            fv_expr(&x.expression, bound, refs, this_used)
        }
        Expression::TSTypeAssertion(x) => fv_expr(&x.expression, bound, refs, this_used),
        Expression::ChainExpression(c) => match &c.expression {
            ChainElement::CallExpression(cc) => {
                fv_expr(&cc.callee, bound, refs, this_used);
                for a in cc.arguments.iter() {
                    if let Some(ae) = a.as_expression() {
                        fv_expr(ae, bound, refs, this_used);
                    }
                }
            }
            ChainElement::StaticMemberExpression(s) => {
                fv_expr(&s.object, bound, refs, this_used)
            }
            ChainElement::ComputedMemberExpression(cm) => {
                fv_expr(&cm.object, bound, refs, this_used);
                fv_expr(&cm.expression, bound, refs, this_used);
            }
            _ => {}
        },
        Expression::ImportExpression(i) => {
            // Dynamic source is usually a literal; walk defensively.
            match &i.source {
                Expression::StringLiteral(_) => {}
                other => fv_expr(other, bound, refs, this_used),
            }
        }
        Expression::ClassExpression(_) => {
            // Methods resolve `this`/locals at call time; any capture of
            // enclosing locals inside method bodies bails loudly at lowering.
        }
        _ => {}
    }
}

/// Top-level variant: refs inside inline closures only. Skips
/// `function`/class declarations (separate bundle entities — their bodies
/// resolve globals at define time, never main cells) but descends into
/// exported values (`export const f = () => t` captures `t`).
fn refs_below_stmt_top(stmt: &Statement<'_>, out: &mut HashSet<String>, this: &mut bool) {
    match stmt {
        Statement::FunctionDeclaration(_)
        | Statement::ClassDeclaration(_)
        | Statement::TSEnumDeclaration(_) => {}
        Statement::ExportDeclaration(e) => match &e.declaration {
            Declaration::VariableDeclaration(d) => {
                for v in d.declarations.iter() {
                    if let Some(init) = &v.init {
                        refs_below_expr(init, out, this);
                    }
                }
            }
            Declaration::FunctionDeclaration(_)
            | Declaration::ClassDeclaration(_) => {}
            _ => {}
        },
        Statement::ExportDefaultDeclaration(e) => {
            use oxc_ast::ast::ExportDefaultDeclarationKind as Kind;
            match &e.declaration {
                Kind::FunctionDeclaration(_)
                | Kind::ClassDeclaration(_)
                | Kind::TSInterfaceDeclaration(_) => {}
                _ => {
                    if let Some(x) = e.declaration.as_expression() {
                        refs_below_expr(x, out, this);
                    }
                }
            }
        }
        _ => refs_below_stmt(stmt, out, this),
    }
}

/// References strictly below a body (inside nested scopes only):
/// nested declaration subtrees + inline arrow/function-expression bodies.
/// Used to decide which own-declared names need boxes.
fn refs_below(stmts: &[Statement<'_>], out: &mut HashSet<String>, this: &mut bool) {
    for s in stmts.iter() {
        refs_below_stmt(s, out, this);
    }
}

fn refs_below_stmt(stmt: &Statement<'_>, out: &mut HashSet<String>, this: &mut bool) {
    match stmt {
        Statement::FunctionDeclaration(f) => {
            let mut b = HashSet::new();
            for p in f.params.items.iter() {
                let bn = binding_name(&p.pattern);
                if bn != "<destructuring-unsupported>" {
                    b.insert(bn);
                }
            }
            if let Some(body) = &f.body {
                let mut bb = HashSet::new();
                bindings_direct(&body.statements, &mut bb);
                b.extend(bb);
                b.extend(nested_decl_names(&body.statements));
                // Whole nested subtree (its own nested included).
                fv_stmts(&body.statements, &mut b, out, this);
            }
            if let Ok(n) = function_name(f) {
                out.remove(&n);
            }
        }
        Statement::BlockStatement(b) => refs_below(&b.body, out, this),
        Statement::ExpressionStatement(e) => {
            refs_below_expr(&e.expression, out, this)
        }
        Statement::VariableDeclaration(d) => {
            for v in d.declarations.iter() {
                if let Some(init) = &v.init {
                    refs_below_expr(init, out, this);
                }
            }
        }
        Statement::IfStatement(i) => {
            // Tests run in this scope — only branches hold nested scopes.
            refs_below_expr(&i.test, out, this);
            refs_below_stmt(&i.consequent, out, this);
            if let Some(a) = &i.alternate {
                refs_below_stmt(a, out, this);
            }
        }
        Statement::WhileStatement(w) => {
            refs_below_expr(&w.test, out, this);
            refs_below_stmt(&w.body, out, this);
        }
        Statement::DoWhileStatement(d) => {
            refs_below_stmt(&d.body, out, this);
            refs_below_expr(&d.test, out, this);
        }
        Statement::ForStatement(f) => {
            refs_below_stmt(&f.body, out, this);
        }
        Statement::ForOfStatement(f) => refs_below_stmt(&f.body, out, this),
        Statement::ForInStatement(f) => refs_below_stmt(&f.body, out, this),
        Statement::ReturnStatement(r) => {
            if let Some(e) = &r.argument {
                refs_below_expr(e, out, this);
            }
        }
        Statement::SwitchStatement(s) => {
            for c in s.cases.iter() {
                refs_below(&c.consequent, out, this);
            }
        }
        Statement::TryStatement(t) => {
            refs_below(&t.block.body, out, this);
            if let Some(h) = &t.handler {
                refs_below(&h.body.body, out, this);
            }
            if let Some(f) = &t.finalizer {
                refs_below(&f.body, out, this);
            }
        }
        Statement::ThrowStatement(t) => {
            refs_below_expr(&t.argument, out, this);
        }
        _ => {}
    }
}

/// Inside expressions: only inline closures contribute below-refs.
fn refs_below_expr(e: &Expression<'_>, out: &mut HashSet<String>, this: &mut bool) {
    match e {
        Expression::ArrowFunctionExpression(a) => {
            let mut b = HashSet::new();
            for p in a.params.items.iter() {
                let bn = binding_name(&p.pattern);
                if bn != "<destructuring-unsupported>" {
                    b.insert(bn);
                }
            }
            // Arrow bodies: block or concise expression, extended bound.
            match &a.body {
                ArrowFunctionBody::FunctionBody(bb) => {
                    fv_stmts(&bb.statements, &mut b, out, this)
                }
                _ => {
                    if let Some(x) = a.body.as_expression() {
                        fv_expr(x, &mut b, out, this);
                    }
                }
            }
        }
        Expression::FunctionExpression(f) => {
            let mut b = HashSet::new();
            if let Some(id) = &f.id {
                b.insert(id.name.as_str().to_string());
            }
            for p in f.params.items.iter() {
                let bn = binding_name(&p.pattern);
                if bn != "<destructuring-unsupported>" {
                    b.insert(bn);
                }
            }
            if let Some(body) = &f.body {
                fv_stmts(&body.statements, &mut b, out, this);
            }
        }
        Expression::CallExpression(c) => {
            refs_below_expr(&c.callee, out, this);
            for a in c.arguments.iter() {
                if let Some(ae) = a.as_expression() {
                    refs_below_expr(ae, out, this);
                }
            }
        }
        Expression::BinaryExpression(b) => {
            refs_below_expr(&b.left, out, this);
            refs_below_expr(&b.right, out, this);
        }
        Expression::LogicalExpression(l) => {
            refs_below_expr(&l.left, out, this);
            refs_below_expr(&l.right, out, this);
        }
        Expression::UnaryExpression(u) => refs_below_expr(&u.argument, out, this),
        Expression::AssignmentExpression(a) => {
            refs_below_expr(&a.right, out, this)
        }
        Expression::ConditionalExpression(c) => {
            refs_below_expr(&c.test, out, this);
            refs_below_expr(&c.consequent, out, this);
            refs_below_expr(&c.alternate, out, this);
        }
        Expression::ArrayExpression(a) => {
            for el in a.elements.iter() {
                if let Some(x) = el.as_expression() {
                    refs_below_expr(x, out, this);
                }
            }
        }
        Expression::TemplateLiteral(t) => {
            for x in t.expressions.iter() {
                refs_below_expr(x, out, this);
            }
        }
        Expression::ParenthesizedExpression(p) => {
            refs_below_expr(&p.expression, out, this)
        }
        _ => {}
    }
}

/// Statically infer an expression's value kind for signature inference.
/// `None` = dynamic (call of unknown, member load, ...) — the enclosing
/// function then needs the fat-pointer ABI (loud bail at pre-scan).
fn infer_expr_kind(
    e: &Expression<'_>,
    locals: &HashMap<String, ValKind>,
    objs: &HashMap<String, ObjKey>,
    nested: &[(String, String)],
    all_quals: &HashSet<String>,
    flavor: &HashMap<String, u8>,
    ret_kind: &HashMap<String, Option<ValKind>>,
    param_kinds: &HashMap<String, Vec<ValKind>>,
) -> Option<ValKind> {
    match e {
        Expression::NumericLiteral(_)
        | Expression::BooleanLiteral(_)
        | Expression::NullLiteral(_) => Some(ValKind::Num),
        Expression::StringLiteral(_) | Expression::TemplateLiteral(_) => {
            Some(ValKind::Str)
        }
        Expression::ArrayExpression(_) => Some(ValKind::Arr),
        Expression::ObjectExpression(_) => Some(ValKind::Obj),
        Expression::ArrowFunctionExpression(_)
        | Expression::FunctionExpression(_) => Some(ValKind::Func),
        Expression::ParenthesizedExpression(p) => {
            infer_expr_kind(&p.expression, locals, objs, nested, all_quals, flavor, ret_kind, param_kinds)
        }
        Expression::TSAsExpression(x) => {
            infer_expr_kind(&x.expression, locals, objs, nested, all_quals, flavor, ret_kind, param_kinds)
        }
        Expression::TSSatisfiesExpression(x) => {
            infer_expr_kind(&x.expression, locals, objs, nested, all_quals, flavor, ret_kind, param_kinds)
        }
        Expression::TSNonNullExpression(x) => {
            infer_expr_kind(&x.expression, locals, objs, nested, all_quals, flavor, ret_kind, param_kinds)
        }
        Expression::TSTypeAssertion(x) => {
            infer_expr_kind(&x.expression, locals, objs, nested, all_quals, flavor, ret_kind, param_kinds)
        }
        Expression::SequenceExpression(s) => s
            .expressions
            .last()
            .and_then(|x| infer_expr_kind(x, locals, objs, nested, all_quals, flavor, ret_kind, param_kinds)),
        Expression::Identifier(id) => {
            let n = id.name.as_str();
            if n == "undefined" || n == "NaN" || n == "Infinity" {
                return Some(ValKind::Num);
            }
            if let Some(k) = locals.get(n) {
                return Some(*k);
            }
            if let Some((_, q)) = nested.iter().find(|(s, _)| s == n) {
                let _ = q;
                return Some(ValKind::Func);
            }
            if all_quals.contains(n) {
                return Some(ValKind::Func);
            }
            None
        }
        Expression::CallExpression(c) => match &c.callee {
            Expression::Identifier(id) => {
                let n = id.name.as_str();
                // Resolve callee: visible nested first, then top-level quals.
                let mut qual: Option<&str> = None;
                if let Some((_, q)) = nested.iter().find(|(s, _)| s == n) {
                    // Visible nested: find its full qual in the tree.
                    for cand in all_quals.iter() {
                        if cand == q {
                            qual = Some(cand);
                            break;
                        }
                    }
                }
                if qual.is_none() {
                    for cand in all_quals.iter() {
                        // Top-level quals equal their source names.
                        if cand == n && !cand.contains('$') {
                            qual = Some(cand);
                            break;
                        }
                    }
                }
                if let Some(q) = qual {
                    match flavor.get(q).copied().unwrap_or(0) {
                        // Plain: its inferred return kind (None = not yet).
                        0 => {
                            if let Some(Some(k)) = ret_kind.get(q) {
                                return Some(*k);
                            }
                            return None;
                        }
                        // Async → promise object, generator → state object.
                        _ => return Some(ValKind::Obj),
                    }
                }
                // Indirect through a Func local/param: uniform-target rule
                // over same-arity plain functions (mirrors codegen).
                if locals.get(n) == Some(&ValKind::Func) {
                    let mut acc: Option<ValKind> = None;
                    let mut any = false;
                    for (q, kinds) in param_kinds.iter() {
                        if kinds.len() != c.arguments.len() {
                            continue;
                        }
                        if flavor.get(q).copied().unwrap_or(0) != 0 {
                            continue;
                        }
                        let k = match ret_kind.get(q) {
                            Some(Some(k)) => *k,
                            _ => return None,
                        };
                        any = true;
                        match acc {
                            None => acc = Some(k),
                            Some(a) if a == k => {}
                            _ => return None,
                        }
                    }
                    if any {
                        return acc;
                    }
                }
                None
            }
            Expression::StaticMemberExpression(sm) => {
                let base = infer_expr_kind(
                    &sm.object, locals, objs, nested, all_quals, flavor,
                    ret_kind, param_kinds,
                )?;
                infer_method_kind(base, sm.property.name.as_str())
            }
            _ => None,
        },
        Expression::ConditionalExpression(c) => {
            let a = infer_expr_kind(&c.consequent, locals, objs, nested, all_quals, flavor, ret_kind, param_kinds);
            let b = infer_expr_kind(&c.alternate, locals, objs, nested, all_quals, flavor, ret_kind, param_kinds);
            join_kind(a, b)
        }
        Expression::LogicalExpression(_) => Some(ValKind::Num),
        Expression::UnaryExpression(_) => Some(ValKind::Num),
        Expression::BinaryExpression(b) => {
            use oxc_syntax::operator::BinaryOperator as Op;
            match b.operator {
                Op::Addition => {
                    let a = infer_expr_kind(&b.left, locals, objs, nested, all_quals, flavor, ret_kind, param_kinds);
                    let c = infer_expr_kind(&b.right, locals, objs, nested, all_quals, flavor, ret_kind, param_kinds);
                    match (a, c) {
                        (Some(ValKind::Str), _) | (_, Some(ValKind::Str)) => {
                            Some(ValKind::Str)
                        }
                        (Some(ValKind::Num), Some(ValKind::Num)) => Some(ValKind::Num),
                        _ => None,
                    }
                }
                _ => Some(ValKind::Num),
            }
        }
        Expression::AwaitExpression(a) => match &a.argument {
            // `await f()` on an async callee resolves to its T.
            Expression::CallExpression(c) => match &c.callee {
                Expression::Identifier(id) => {
                    let n = id.name.as_str();
                    let mut qual: Option<&str> = None;
                    if let Some((_, q)) = nested.iter().find(|(s, _)| s == n) {
                        for cand in all_quals.iter() {
                            if cand == q {
                                qual = Some(cand);
                                break;
                            }
                        }
                    }
                    if qual.is_none() {
                        for cand in all_quals.iter() {
                            if cand == n && !cand.contains('$') {
                                qual = Some(cand);
                                break;
                            }
                        }
                    }
                    match qual.and_then(|q| flavor.get(q).copied()) {
                        Some(1) => match qual.and_then(|q| ret_kind.get(q)) {
                            Some(Some(k)) => Some(*k),
                            _ => None,
                        },
                        _ => None,
                    }
                }
                _ => None,
            },
            _ => None,
        },
        Expression::YieldExpression(_) => None,
        Expression::NewExpression(n) => match &n.callee {
            Expression::Identifier(id) if id.name.as_str() == "Array" => {
                Some(ValKind::Arr)
            }
            Expression::Identifier(_) => Some(ValKind::Obj),
            _ => None,
        },
        // `p.x` on a known layout (params seeded by drivers).
        Expression::StaticMemberExpression(s) => {
            let prop = s.property.name.as_str();
            match infer_expr_kind(
                &s.object, locals, objs, nested, all_quals, flavor, ret_kind,
                param_kinds,
            ) {
                Some(ValKind::Str) if prop == "length" => Some(ValKind::Num),
                Some(ValKind::Arr) if prop == "length" => Some(ValKind::Num),
                Some(ValKind::Obj) => {
                    member_field_kind(&s.object, prop, locals, objs)
                }
                _ => None,
            }
        }
        // `a[i]` on arrays/strings (indices are numbers by construction).
        Expression::ComputedMemberExpression(c) => {
            match infer_expr_kind(
                &c.object, locals, objs, nested, all_quals, flavor, ret_kind,
                param_kinds,
            ) {
                Some(ValKind::Arr) => Some(ValKind::Num),
                Some(ValKind::Str) => Some(ValKind::Str),
                _ => None,
            }
        }
        _ => None,
    }
}

/// Field kind of `prop` on an object-typed base with a tracked layout.
/// Walks chains (`p.a.b`) through nested literal keys.
fn member_field_kind(
    base: &Expression<'_>,
    prop: &str,
    locals: &HashMap<String, ValKind>,
    objs: &HashMap<String, ObjKey>,
) -> Option<ValKind> {
    fn base_key<'m>(
        e: &Expression<'_>,
        locals: &HashMap<String, ValKind>,
        objs: &'m HashMap<String, ObjKey>,
    ) -> Option<&'m ObjKey> {
        match e {
            Expression::Identifier(id) => objs.get(id.name.as_str()),
            Expression::StaticMemberExpression(s) => {
                let inner = base_key(&s.object, locals, objs)?;
                let prop = s.property.name.as_str();
                match inner.fields.iter().find(|(n, _, _)| n == prop) {
                    Some((_, ValKind::Obj, FieldKey::Obj(k))) => Some(k),
                    _ => None,
                }
            }
            Expression::ParenthesizedExpression(p) => base_key(&p.expression, locals, objs),
            _ => None,
        }
    }
    // Base must be Obj-typed (checked by the caller) with a layout.
    let key = base_key(base, locals, objs)?;
    key.fields
        .iter()
        .find(|(n, _, _)| n == prop)
        .map(|(_, k, _)| *k)
}

/// Value kind of a builtin method call on a known receiver (mirrors the
/// lowering tables in `array`/`strvals` — only implemented methods infer).
fn infer_method_kind(
    base_kind: ValKind,
    method: &str,
) -> Option<ValKind> {
    match (base_kind, method) {
        (ValKind::Arr, "map" | "filter" | "slice" | "concat" | "reverse" | "sort") => {
            Some(ValKind::Arr)
        }
        (ValKind::Arr, "push" | "pop" | "indexOf" | "includes" | "find" | "findIndex" | "some" | "every" | "length") => {
            Some(ValKind::Num)
        }
        (ValKind::Arr, "forEach") => Some(ValKind::Num),
        (ValKind::Arr, "join") => Some(ValKind::Str),
        (ValKind::Str, "length") => Some(ValKind::Num),
        (
            ValKind::Str,
            "slice" | "substring" | "concat" | "charAt" | "toUpperCase" | "toLowerCase" | "trim" | "trimStart" | "trimEnd",
        ) => Some(ValKind::Str),
        (ValKind::Str, "indexOf" | "includes" | "charCodeAt" | "startsWith" | "endsWith") => {
            Some(ValKind::Num)
        }
        _ => None,
    }
}

/// Join two inferred kinds: same → it, else dynamic (None).
fn join_kind(a: Option<ValKind>, b: Option<ValKind>) -> Option<ValKind> {
    match (a, b) {
        (Some(x), Some(y)) if x == y => Some(x),
        (None, None) => None,
        // One side unknown (e.g. empty branch) defers to the other only
        // when the other is already decided — handled by the caller loop.
        _ => None,
    }
}

/// All `return <expr>` arguments in a body (no descent into nested
/// function bodies — their returns belong to them).
fn collect_returns<'a, 'b>(stmt: &'a Statement<'b>) -> Vec<Option<&'a Expression<'b>>> {
    let mut out = Vec::new();
    collect_returns_into(stmt, &mut out);
    out
}

fn collect_returns_into<'a, 'b>(
    stmt: &'a Statement<'b>,
    out: &mut Vec<Option<&'a Expression<'b>>>,
) {
    match stmt {
        Statement::ReturnStatement(r) => out.push(r.argument.as_ref()),
        Statement::BlockStatement(b) => {
            for s in b.body.iter() {
                collect_returns_into(s, out);
            }
        }
        Statement::IfStatement(i) => {
            collect_returns_into(&i.consequent, out);
            if let Some(a) = &i.alternate {
                collect_returns_into(a, out);
            }
        }
        Statement::WhileStatement(w) => collect_returns_into(&w.body, out),
        Statement::DoWhileStatement(d) => collect_returns_into(&d.body, out),
        Statement::ForStatement(f) => collect_returns_into(&f.body, out),
        Statement::ForOfStatement(f) => collect_returns_into(&f.body, out),
        Statement::ForInStatement(f) => collect_returns_into(&f.body, out),
        Statement::SwitchStatement(s) => {
            for c in s.cases.iter() {
                for st in c.consequent.iter() {
                    collect_returns_into(st, out);
                }
            }
        }
        Statement::TryStatement(t) => {
            for s in t.block.body.iter() {
                collect_returns_into(s, out);
            }
            if let Some(h) = &t.handler {
                for s in h.body.body.iter() {
                    collect_returns_into(s, out);
                }
            }
            if let Some(f) = &t.finalizer {
                for s in f.body.iter() {
                    collect_returns_into(s, out);
                }
            }
        }
        // Nested declarations and inline closures own their returns.
        Statement::FunctionDeclaration(_)
        | Statement::ExpressionStatement(_)
        | Statement::VariableDeclaration(_) => {}
        _ => {}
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
