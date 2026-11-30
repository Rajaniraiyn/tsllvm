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
    else if (isa<LLVM::LLVMPointerType>(op.getResult().getType())) {
      if (!rt.useJscEncoding)
        value = LLVM::AndOp::create(rw, loc, value,
                                    rt.constI64(rw, loc, TSV_POINTER_MASK));
      rw.replaceOpWithNewOp<LLVM::IntToPtrOp>(op, rt.ptr(), value);
    } else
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
    else if (isa<LLVM::LLVMPointerType>(value.getType())) {
      Value bits = LLVM::PtrToIntOp::create(rw, loc, rt.i64(), value);
      if (!rt.useJscEncoding)
        bits = LLVM::OrOp::create(rw, loc, bits,
                                  rt.constI64(rw, loc, TSV_NANBOX_STRING));
      rw.replaceOp(op, bits);
    } else {
      Value yes = rt.constI64(rw, loc, rt.immediate(TSV_IMM_TRUE));
      Value no = rt.constI64(rw, loc, rt.immediate(TSV_IMM_FALSE));
      rw.replaceOpWithNewOp<LLVM::SelectOp>(op, value, yes, no);
    }
    return success();
  }
};

struct StringRefLiteralLowering : RtPattern<dyn::StringRefLiteralOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::StringRefLiteralOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.stringValue(rw, op.getLoc(), op.getValue(), true));
    return success();
  }
};

template <typename Op> struct StringRefPredicateLowering : RtPattern<Op> {
  using RtPattern<Op>::RtPattern;
  using RtPattern<Op>::rt;
  using typename RtPattern<Op>::OpAdaptor;

  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    StringRef helper = std::is_same_v<Op, dyn::StringRefTruthyOp>
                           ? "tsllvm_rt_string_ref_truthy"
                           : "tsllvm_rt_string_ref_equal";
    Value result =
        rt.call(rw, op.getLoc(), helper, rt.i32(), adaptor.getOperands());
    rw.template replaceOpWithNewOp<LLVM::TruncOp>(op, rw.getI1Type(), result);
    return success();
  }
};
