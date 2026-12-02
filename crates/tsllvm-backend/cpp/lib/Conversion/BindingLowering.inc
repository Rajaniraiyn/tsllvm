// Included by DynToLLVM.cpp after the shared runtime ABI helpers.

namespace {

struct CopyDataPropertiesLowering : RtPattern<dyn::CopyDataPropertiesOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::CopyDataPropertiesOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    ValueRange excluded = adaptor.getExcluded();
    Value keys = rt.stackArgs(rw, op, excluded);
    Value count = rt.constI64(rw, loc, excluded.size());
    rw.replaceOp(
        op, rt.call(rw, loc, "tsllvm_rt_copy_data_properties", rt.i64(),
                    {adaptor.getTarget(), adaptor.getSource(), keys, count}));
    return success();
  }
};

struct ArgumentsNewLowering : RtPattern<dyn::ArgumentsNewOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::ArgumentsNewOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value mapped = rt.constI64(rw, loc, op.getMapped());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_arguments_new", rt.i64(),
                             {adaptor.getFunction(), adaptor.getArgs(),
                              adaptor.getCount(), mapped}));
    return success();
  }
};

struct ArgumentsMapLowering : RtPattern<dyn::ArgumentsMapOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::ArgumentsMapOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value index = rt.constI64(rw, loc, op.getIndex());
    rt.call(rw, loc, "tsllvm_rt_arguments_map", rt.voidTy(),
            {adaptor.getObject(), adaptor.getCell(), index});
    rw.eraseOp(op);
    return success();
  }
};
struct BindingPresentLowering : RtPattern<dyn::BindingPresentOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::BindingPresentOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value hole = rt.constI64(rw, loc, rt.immediate(TSV_IMM_HOLE));
    rw.replaceOpWithNewOp<LLVM::ICmpOp>(op, LLVM::ICmpPredicate::ne,
                                        adaptor.getValue(), hole);
    return success();
  }
};

} // namespace

void populateBindingPatterns(const TypeConverter &converter,
                             RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<BindingPresentLowering, CopyDataPropertiesLowering,
               ArgumentsNewLowering, ArgumentsMapLowering>(
      converter, patterns.getContext(), rt);
}
