namespace {

struct NativeCellLowering : RtPattern<dyn::NativeCellOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::NativeCellOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value cell = rt.call(rw, loc, "tsllvm_rt_cell_alloc", {});
    LLVM::StoreOp::create(rw, loc, adaptor.getInitial(), cell);
    rw.replaceOp(op, cell);
    return success();
  }
};

struct NativeLoadLowering : RtPattern<dyn::NativeLoadOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::NativeLoadOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOpWithNewOp<LLVM::LoadOp>(op, op.getValue().getType(),
                                        adaptor.getRef());
    return success();
  }
};

struct NativeStoreLowering : RtPattern<dyn::NativeStoreOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::NativeStoreOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOpWithNewOp<LLVM::StoreOp>(op, adaptor.getValue(),
                                         adaptor.getRef());
    return success();
  }
};

} // namespace

void populateNativeStoragePatterns(const TypeConverter &converter,
                                   RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<NativeCellLowering, NativeLoadLowering, NativeStoreLowering>(
      converter, patterns.getContext(), rt);
}
