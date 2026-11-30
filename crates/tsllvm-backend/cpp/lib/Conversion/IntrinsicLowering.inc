// Included by DynToLLVM.cpp after the shared runtime ABI helpers.

struct IntrinsicTarget {
  StringRef runtime;
  StringRef scalar;
};

// The ID is verified and static in dyn.intrinsic.call. Resolve it here so a
// compiled call retains only its native entry, even when LLVM inlining is off.
static IntrinsicTarget intrinsicTarget(uint64_t id) {
  switch (id) {
#define BUILTIN_ENTRY(id, symbol, call)                                        \
  case id:                                                                     \
    return {#symbol, {}};
#define MATH_ENTRY(id, symbol, scalar)                                         \
  case id:                                                                     \
    return {#symbol, scalar};
#include "tsllvm_intrinsic_entries.def"
#undef MATH_ENTRY
#undef BUILTIN_ENTRY
  default:
    llvm_unreachable("invalid intrinsic ID");
  }
}

template <typename Op> struct IntrinsicLowering : RtPattern<Op> {
  using RtPattern<Op>::rt;
  using RtPattern<Op>::RtPattern;
  using typename RtPattern<Op>::OpAdaptor;

  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value result;
    if constexpr (std::is_same_v<Op, dyn::IntrinsicPristineOp>) {
      if (rt.forceIntrinsicMiss) {
        rw.replaceOpWithNewOp<LLVM::ConstantOp>(op, rw.getI1Type(),
                                                rw.getBoolAttr(false));
        return success();
      }
      Value id = rt.constI64(rw, loc, op.getId());
      Value pristine =
          rt.call(rw, loc, "tsllvm_rt_intrinsic_pristine", rt.i32(), {id});
      result = LLVM::TruncOp::create(rw, loc, rw.getI1Type(), pristine);
    } else if constexpr (std::is_same_v<Op, dyn::RealmGlobalOp>) {
      result = rt.call(rw, loc, "tsllvm_rt_realm_global", rt.i64(), {});
    } else if constexpr (std::is_same_v<Op, dyn::BuiltinLinkOp> ||
                         std::is_same_v<Op, dyn::BuiltinGetOp>) {
      StringRef symbol;
      switch (op.getModuleId()) {
#define BUILTIN_MODULE(name, load, mode)                                       \
  case BUILTIN_MODULE_##name:                                                  \
    symbol = "tsllvm_rt_builtin_" #name;                                       \
    break;
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#include "tsllvm_intrinsics.def"
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
#undef BUILTIN_MODULE
      default:
        return rw.notifyMatchFailure(op, "unknown built-in module");
      }
      uint64_t slot = UINT64_MAX;
      if constexpr (std::is_same_v<Op, dyn::BuiltinGetOp>)
        slot = op.getSlot();
      result = rt.call(rw, loc, symbol, rt.i64(), {rt.constI64(rw, loc, slot)});
    } else if constexpr (std::is_same_v<Op, dyn::IntrinsicCallOp>) {
      ValueRange args = adaptor.getArgs();
      IntrinsicTarget target = intrinsicTarget(op.getId());
      if (!target.scalar.empty() && args.size() == 1) {
        lowerMathUnary(op, args.front(), target.scalar, rt, rw);
        return success();
      }
      Value data = rt.stackArgs(rw, op, args);
      if (!data)
        return rw.notifyMatchFailure(op, "expected a function body");
      Value count = rt.constI64(rw, loc, args.size());
      result = rt.call(rw, loc, target.runtime, rt.i64(), {data, count});
    } else if constexpr (std::is_same_v<Op, dyn::IntrinsicValueOp>) {
      result = rt.call(rw, loc, "tsllvm_rt_intrinsic_value", rt.i64(),
                       {rt.constI64(rw, loc, op.getId())});
    } else if constexpr (std::is_same_v<Op, dyn::SloppyReceiverOp>) {
      result = rt.call(rw, loc, "tsllvm_rt_sloppy_receiver", rt.i64(),
                       {adaptor.getValue()});
    } else {
      StringRef name = op.getName();
      Value key = rt.bytesPtr(rw, loc, name);
      Value length = rt.constI64(rw, loc, name.size());
      Value allowMissing = rt.constI64(rw, loc, op.getAllowMissing());
      result = rt.call(rw, loc, "tsllvm_rt_realm_get", rt.i64(),
                       {key, length, allowMissing});
    }
    rw.replaceOp(op, result);
    return success();
  }
};
