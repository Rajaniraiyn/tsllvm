// Included by DynToLLVM.cpp before the shared intrinsic lowering.

static Value mathConstant(OpBuilder &b, Location loc, double value) {
  return LLVM::ConstantOp::create(b, loc, b.getF64Type(),
                                  b.getF64FloatAttr(value));
}

static Value mathIntrinsic(OpBuilder &b, Location loc, StringRef name,
                           ValueRange args) {
  return LLVM::CallIntrinsicOp::create(b, loc, b.getF64Type(),
                                       b.getStringAttr(name), args)
      .getResult(0);
}

static Value mathScalar(ConversionPatternRewriter &rw, Location loc,
                        StringRef kind, ArrayRef<Value> args, Block *exit,
                        Runtime &rt) {
  Value x = args.front();
  if (kind == "round") {
    Value below = mathIntrinsic(rw, loc, "llvm.floor", {x});
    Value fraction = LLVM::FSubOp::create(rw, loc, x, below);
    // Adding 0.5 to x first can incorrectly round a value just below a tie.
    // The ordered comparison also selects floor(x) for NaN and infinities.
    Value up = LLVM::FCmpOp::create(rw, loc, LLVM::FCmpPredicate::oge, fraction,
                                    mathConstant(rw, loc, 0.5));
    Value above =
        LLVM::FAddOp::create(rw, loc, below, mathConstant(rw, loc, 1));
    Value rounded = LLVM::SelectOp::create(rw, loc, up, above, below);
    return mathIntrinsic(rw, loc, "llvm.copysign", {rounded, x});
  }
  if (kind == "sign") {
    Value zeroOrNaN = LLVM::FCmpOp::create(rw, loc, LLVM::FCmpPredicate::ueq, x,
                                           mathConstant(rw, loc, 0));
    Value signedOne =
        mathIntrinsic(rw, loc, "llvm.copysign", {mathConstant(rw, loc, 1), x});
    return LLVM::SelectOp::create(rw, loc, zeroOrNaN, x, signedOne);
  }
  if (kind == "fround") {
    Value single = LLVM::FPTruncOp::create(rw, loc, rw.getF32Type(), x);
    return LLVM::FPExtOp::create(rw, loc, rw.getF64Type(), single);
  }
  if (kind == "clz32" || kind == "imul") {
    Value word = lowerNumberToInt32(rw, loc, x, exit, rt);
    if (kind == "clz32") {
      Value zeroIsPoison = LLVM::ConstantOp::create(rw, loc, rw.getI1Type(),
                                                    rw.getBoolAttr(false));
      word = LLVM::CallIntrinsicOp::create(rw, loc, rt.i32(),
                                           rw.getStringAttr("llvm.ctlz"),
                                           ValueRange{word, zeroIsPoison})
                 .getResult(0);
    } else {
      Value rhs = lowerNumberToInt32(rw, loc, args[1], exit, rt);
      word = LLVM::MulOp::create(rw, loc, word, rhs);
    }
    return LLVM::SIToFPOp::create(rw, loc, rw.getF64Type(), word);
  }
  return mathIntrinsic(rw, loc, kind, args);
}

static void lowerMath(dyn::IntrinsicCallOp op, ValueRange inputs,
                      StringRef kind, Runtime &rt,
                      ConversionPatternRewriter &rw) {
  Location loc = op.getLoc();
  Block *entry = op->getBlock();
  Block *exit = rw.splitBlock(entry, op->getIterator());
  BlockArgument result = exit->addArgument(rt.i64(), loc);
  rw.setInsertionPointToEnd(entry);

  bool maximum = kind == "llvm.maximum";
  bool reduce = maximum || kind == "llvm.minimum";
  SmallVector<Value, 2> scalars;
  Value value;
  if (reduce)
    value = mathConstant(rw, loc, maximum ? -INFINITY : INFINITY);
  size_t arity = reduce ? inputs.size() : kind == "imul" ? 2 : 1;
  Value exception = rt.constI64(rw, loc, rt.immediate(TSV_IMM_EXCEPTION));
  for (size_t i = 0; i < arity; ++i) {
    Value scalar;
    if (i < inputs.size()) {
      // Every ToNumber runs in order. Only an abrupt completion exits early.
      Value number =
          rt.call(rw, loc, "tsllvm_rt_unary_plus", rt.i64(), {inputs[i]});
      Value failed = LLVM::ICmpOp::create(rw, loc, LLVM::ICmpPredicate::eq,
                                          number, exception);
      Block *coerce = rw.getInsertionBlock();
      Block *next = rw.createBlock(exit);
      rw.setInsertionPointToEnd(coerce);
      auto branch = LLVM::CondBrOp::create(
          rw, loc, failed, exit, ValueRange{exception}, next, ValueRange{});
      if (rt.options.exceptionBranchWeights)
        branch.setBranchWeightsAttr(exceptionWeights(loc.getContext()));
      rw.setInsertionPointToEnd(next);
      scalar = decodeNumber(rw, loc, number, rt);
    } else {
      // Missing arguments are undefined, which ToNumber converts to NaN.
      scalar = mathConstant(rw, loc, NAN);
    }
    if (reduce)
      value = mathIntrinsic(rw, loc, kind, {value, scalar});
    else
      scalars.push_back(scalar);
  }
  if (!reduce)
    value = mathScalar(rw, loc, kind, scalars, exit, rt);

  Value boxed = encodeNumber(rw, loc, value, false, rt);
  LLVM::BrOp::create(rw, loc, ValueRange{boxed}, exit);
  rw.replaceOp(op, result);
}
