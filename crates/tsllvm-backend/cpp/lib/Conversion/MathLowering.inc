// Included by DynToLLVM.cpp before the shared intrinsic lowering.

struct MathTarget {
  StringRef runtime;
  StringRef intrinsic;
};

static MathTarget mathTarget(uint64_t id) {
  switch (id) {
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define MATH_METHOD(name, arity, policy, entry, llvm)                          \
  case INTR_Math_##name:                                                       \
    return {"tsllvm_rt_math_" #name, llvm};
#include "tsllvm_intrinsics.def"
#undef MATH_METHOD
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
  default:
    return {};
  }
}

static void lowerMathUnary(dyn::IntrinsicCallOp op, Value input,
                           StringRef intrinsic, Runtime &rt,
                           ConversionPatternRewriter &rw) {
  Location loc = op.getLoc();
  Block *entry = op->getBlock();
  Block *join = rw.splitBlock(entry, op->getIterator());
  Block *compute = rw.createBlock(join);
  BlockArgument result = join->addArgument(rt.i64(), loc);

  // Honor ToNumber and its abrupt completion before unboxing.
  rw.setInsertionPointToEnd(entry);
  Value number = rt.call(rw, loc, "tsllvm_rt_unary_plus", rt.i64(), {input});
  Value exception = rt.constI64(rw, loc, rt.immediate(TSV_IMM_EXCEPTION));
  Value failed =
      LLVM::ICmpOp::create(rw, loc, LLVM::ICmpPredicate::eq, number, exception);
  LLVM::CondBrOp::create(rw, loc, failed, join, ValueRange{exception}, compute,
                         ValueRange{});

  rw.setInsertionPointToEnd(compute);
  Value offset;
  if (rt.useJscEncoding) {
    offset = rt.constI64(rw, loc, TSV_JSC_DOUBLE_OFFSET);
    number = LLVM::SubOp::create(rw, loc, number, offset);
  }
  Type f64 = rw.getF64Type();
  Value scalar = LLVM::BitcastOp::create(rw, loc, f64, number);
  Value value =
      LLVM::CallIntrinsicOp::create(rw, loc, f64, rw.getStringAttr(intrinsic),
                                    ValueRange{scalar})
          .getResult(0);

  // The sign and payload of a hardware NaN must not overlap a boxed tag.
  Value isNan =
      LLVM::FCmpOp::create(rw, loc, LLVM::FCmpPredicate::uno, value, value);
  Value raw = LLVM::BitcastOp::create(rw, loc, rt.i64(), value);
  Value nan = rt.constI64(rw, loc, TSV_CANONICAL_NAN);
  Value boxed = LLVM::SelectOp::create(rw, loc, isNan, nan, raw);
  if (offset)
    boxed = LLVM::AddOp::create(rw, loc, boxed, offset);
  LLVM::BrOp::create(rw, loc, ValueRange{boxed}, join);
  rw.replaceOp(op, result);
}
