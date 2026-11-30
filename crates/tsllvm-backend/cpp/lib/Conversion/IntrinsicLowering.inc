// Included by DynToLLVM.cpp after the shared runtime ABI helpers.

struct IntrinsicTarget {
  StringRef runtime;
  StringRef scalar;
};

// The ID is verified and static in dyn.intrinsic.call. Resolve it here so a
// compiled call retains only its native entry, even when LLVM inlining is off.
static IntrinsicTarget intrinsicTarget(uint64_t id) {
  switch (id) {
#define CONSOLE(name, formatter, args, effects, specialization)                \
  case INTR_##name:                                                            \
    return {"tsllvm_rt_builtin_" #name, {}};
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)          \
  case INTR_##name:                                                            \
    return {"tsllvm_rt_builtin_" #name, {}};
#define GLOBAL_METHOD(owner, name, arity, handler, effects)                    \
  case INTR_##owner##_##name:                                                  \
    return {"tsllvm_rt_builtin_" #owner "_" #name, {}};
#define INTERNAL(name, handler)                                                \
  case INTR_##name:                                                            \
    return {"tsllvm_rt_builtin_" #name, {}};
#define MATH_METHOD(name, arity, policy, entry, scalar)                        \
  case INTR_Math_##name:                                                       \
    return {"tsllvm_rt_math_" #name, scalar};
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#include "tsllvm_intrinsics.def"
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef MATH_METHOD
#undef INTERNAL
#undef GLOBAL_METHOD
#undef CONSTRUCTOR
#undef CONSOLE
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
    } else if constexpr (std::is_same_v<Op, dyn::RealmConsoleOp>) {
      result = rt.call(rw, loc, "tsllvm_rt_realm_console", rt.i64(), {});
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
