struct Test262InstallLowering : RtPattern<dyn::Test262InstallOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::Test262InstallOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rt.call(rw, op.getLoc(), "tsllvm_rt_test262_install", rt.voidTy(), {});
    rw.eraseOp(op);
    return success();
  }
};
