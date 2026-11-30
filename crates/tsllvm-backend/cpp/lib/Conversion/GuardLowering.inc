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
    unsigned numeric = rt.bindingFacts.subtraction.lookup(op).numericOperands;
    if (numeric == 3) {
      rw.replaceOpWithNewOp<LLVM::ConstantOp>(op, rw.getI1Type(),
                                              rw.getBoolAttr(true));
      return success();
    }
    Value boundary = rt.constI64(rw, loc,
                                 rt.useJscEncoding ? TSV_JSC_DOUBLE_OFFSET
                                                   : TSV_NANBOX_FIRST_TAG);
    auto predicate =
        rt.useJscEncoding ? LLVM::ICmpPredicate::uge : LLVM::ICmpPredicate::ult;
    auto isNumber = [&](Value value) {
      return LLVM::ICmpOp::create(rw, loc, predicate, value, boundary)
          .getResult();
    };
    if (numeric == 1)
      rw.replaceOp(op, isNumber(rhs));
    else if (numeric == 2)
      rw.replaceOp(op, isNumber(lhs));
    else {
      Value leftNum = isNumber(lhs);
      Value rightNum = isNumber(rhs);
      rw.replaceOpWithNewOp<LLVM::AndOp>(op, leftNum, rightNum);
    }
    return success();
  }
};

// Shared by the guarded operation and generic subtraction whose operands
// have been proved numeric.
Value lowerNumberSub(OpBuilder &builder, Location loc, Value lhs, Value rhs,
                     bool bounded, Runtime &rt) {
  uint64_t offset = rt.useJscEncoding ? TSV_JSC_DOUBLE_OFFSET : 0;
  Value doubleOffset;
  if (offset)
    doubleOffset = rt.constI64(builder, loc, offset);
  auto unbox = [&](Value boxed) -> Value {
    if (offset)
      boxed = LLVM::SubOp::create(builder, loc, boxed, doubleOffset);
    return LLVM::BitcastOp::create(builder, loc, builder.getF64Type(), boxed);
  };
  Value left = unbox(lhs);
  Value right = unbox(rhs);
  Value difference = LLVM::FSubOp::create(builder, loc, left, right);
  Value boxed = LLVM::BitcastOp::create(builder, loc, rt.i64(), difference);
  if (!bounded) {
    Value isNan = LLVM::FCmpOp::create(builder, loc, LLVM::FCmpPredicate::uno,
                                       difference, difference);
    Value nan = rt.constI64(builder, loc, TSV_CANONICAL_NAN);
    boxed = LLVM::SelectOp::create(builder, loc, isNan, nan, boxed);
  }
  if (offset)
    boxed = LLVM::AddOp::create(builder, loc, boxed, doubleOffset);
  return boxed;
}

struct NumberSubLowering : RtPattern<dyn::NumberSubOp> {
  using RtPattern<dyn::NumberSubOp>::rt;
  using RtPattern<dyn::NumberSubOp>::RtPattern;

  LogicalResult matchAndRewrite(dyn::NumberSubOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    bool bounded = rt.bindingFacts.subtraction.lookup(op).bounded;
    rw.replaceOp(op, lowerNumberSub(rw, op.getLoc(), adaptor.getLhs(),
                                    adaptor.getRhs(), bounded, rt));
    return success();
  }
};
