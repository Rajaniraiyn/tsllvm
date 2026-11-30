struct TypeHintLowering : RtPattern<dyn::TypeHintOp> {
  using RtPattern<dyn::TypeHintOp>::RtPattern;
  LogicalResult matchAndRewrite(dyn::TypeHintOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, adaptor.getValue());
    return success();
  }
};

struct NumberPairLowering : RtPattern<dyn::NumberPairOp> {
  using RtPattern<dyn::NumberPairOp>::rt;
  using RtPattern<dyn::NumberPairOp>::RtPattern;

  LogicalResult matchAndRewrite(dyn::NumberPairOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value lhs = adaptor.getLhs(), rhs = adaptor.getRhs();
    uint64_t offset = rt.useJscEncoding ? TSV_JSC_DOUBLE_OFFSET : 0;
    Value boundary =
        rt.constI64(rw, loc, rt.useJscEncoding ? offset : TSV_NANBOX_FIRST_TAG);
    auto predicate =
        rt.useJscEncoding ? LLVM::ICmpPredicate::uge : LLVM::ICmpPredicate::ult;
    Value leftNum = LLVM::ICmpOp::create(rw, loc, predicate, lhs, boundary);
    Value rightNum = LLVM::ICmpOp::create(rw, loc, predicate, rhs, boundary);
    rw.replaceOpWithNewOp<LLVM::AndOp>(op, leftNum, rightNum);
    return success();
  }
};

struct NumberSubLowering : RtPattern<dyn::NumberSubOp> {
  using RtPattern<dyn::NumberSubOp>::rt;
  using RtPattern<dyn::NumberSubOp>::RtPattern;

  LogicalResult matchAndRewrite(dyn::NumberSubOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value lhs = adaptor.getLhs(), rhs = adaptor.getRhs();
    uint64_t offset = rt.useJscEncoding ? TSV_JSC_DOUBLE_OFFSET : 0;
    Value doubleOffset;
    if (offset)
      doubleOffset = rt.constI64(rw, loc, offset);
    auto unbox = [&](Value boxed) -> Value {
      if (offset)
        boxed = LLVM::SubOp::create(rw, loc, boxed, doubleOffset);
      return LLVM::BitcastOp::create(rw, loc, rw.getF64Type(), boxed);
    };
    Value left = unbox(lhs);
    Value right = unbox(rhs);
    Value difference = LLVM::FSubOp::create(rw, loc, left, right);
    Value isNan = LLVM::FCmpOp::create(rw, loc, LLVM::FCmpPredicate::uno,
                                       difference, difference);
    Value raw = LLVM::BitcastOp::create(rw, loc, rt.i64(), difference);
    Value nan = rt.constI64(rw, loc, TSV_CANONICAL_NAN);
    Value boxed = LLVM::SelectOp::create(rw, loc, isNan, nan, raw);
    if (offset)
      boxed = LLVM::AddOp::create(rw, loc, boxed, doubleOffset);
    rw.replaceOp(op, boxed);
    return success();
  }
};
