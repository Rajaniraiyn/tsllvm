// Included by DynToLLVM.cpp after the shared runtime ABI helpers.

namespace {

struct BinaryFloat64SpanLowering : RtPattern<dyn::BinaryFloat64SpanOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::BinaryFloat64SpanOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value null = LLVM::ZeroOp::create(rw, loc, rt.ptr());
    Value span = null;
    if (!rt.options.forceIntrinsicMiss) {
      Value count = rt.constI64(rw, loc, op.getCount());
      span = rt.call(rw, loc, "tsllvm_rt_f64_span", rt.ptr(),
                     {adaptor.getView(), adaptor.getInitial(), count});
    }
    Value valid =
        LLVM::ICmpOp::create(rw, loc, LLVM::ICmpPredicate::ne, span, null);
    rw.replaceOp(op, ValueRange{span, valid});
    return success();
  }
};

template <typename Op> struct BinaryFloat64AccessLowering : RtPattern<Op> {
  using RtPattern<Op>::RtPattern;
  using RtPattern<Op>::rt;
  using typename RtPattern<Op>::OpAdaptor;

  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Type type = rw.getF64Type();
    Value address =
        LLVM::GEPOp::create(rw, loc, rt.ptr(), type, adaptor.getSpan(),
                            ValueRange{adaptor.getIndex()});
    if constexpr (std::is_same_v<Op, dyn::BinaryFloat64LoadOp>) {
      rw.replaceOp(op, LLVM::LoadOp::create(rw, loc, type, address));
    } else {
      LLVM::StoreOp::create(rw, loc, adaptor.getValue(), address);
      rw.eraseOp(op);
    }
    return success();
  }
};

} // namespace

void populateBinaryPatterns(const TypeConverter &converter,
                            RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<BinaryFloat64SpanLowering,
               BinaryFloat64AccessLowering<dyn::BinaryFloat64LoadOp>,
               BinaryFloat64AccessLowering<dyn::BinaryFloat64StoreOp>>(
      converter, patterns.getContext(), rt);
}
