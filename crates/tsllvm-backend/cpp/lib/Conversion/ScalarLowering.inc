Value decodeNumber(OpBuilder &builder, Location loc, Value boxed, Runtime &rt) {
  if (rt.useJscEncoding) {
    Value offset = rt.constI64(builder, loc, TSV_JSC_DOUBLE_OFFSET);
    boxed = LLVM::SubOp::create(builder, loc, boxed, offset);
  }
  return LLVM::BitcastOp::create(builder, loc, builder.getF64Type(), boxed);
}

Value encodeNumber(OpBuilder &builder, Location loc, Value number, bool nonNaN,
                   Runtime &rt) {
  Value boxed = LLVM::BitcastOp::create(builder, loc, rt.i64(), number);
  if (!nonNaN) {
    Value isNan = LLVM::FCmpOp::create(builder, loc, LLVM::FCmpPredicate::uno,
                                       number, number);
    Value nan = rt.constI64(builder, loc, TSV_CANONICAL_NAN);
    boxed = LLVM::SelectOp::create(builder, loc, isNan, nan, boxed);
  }
  if (rt.useJscEncoding) {
    Value offset = rt.constI64(builder, loc, TSV_JSC_DOUBLE_OFFSET);
    boxed = LLVM::AddOp::create(builder, loc, boxed, offset);
  }
  return boxed;
}

struct UnboxScalarLowering : RtPattern<dyn::UnboxScalarOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::UnboxScalarOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value value = adaptor.getValue();
    if (op.getResult().getType().isF64())
      rw.replaceOp(op, decodeNumber(rw, loc, value, rt));
    else
      rw.replaceOpWithNewOp<LLVM::ICmpOp>(
          op, LLVM::ICmpPredicate::eq, value,
          rt.constI64(rw, loc, rt.immediate(TSV_IMM_TRUE)));
    return success();
  }
};

struct BoxScalarLowering : RtPattern<dyn::BoxScalarOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::BoxScalarOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value value = adaptor.getValue();
    if (value.getType().isF64())
      rw.replaceOp(op, encodeNumber(rw, loc, value, op.getNonNan(), rt));
    else {
      Value yes = rt.constI64(rw, loc, rt.immediate(TSV_IMM_TRUE));
      Value no = rt.constI64(rw, loc, rt.immediate(TSV_IMM_FALSE));
      rw.replaceOpWithNewOp<LLVM::SelectOp>(op, value, yes, no);
    }
    return success();
  }
};
