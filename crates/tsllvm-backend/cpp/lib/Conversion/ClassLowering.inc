namespace {

struct SuperCallLowering : RtPattern<dyn::SuperCallOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::SuperCallOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    ValueRange values = adaptor.getArgs();
    Value buffer = rt.stackArgs(rw, op, values);
    if (!buffer)
      return rw.notifyMatchFailure(op, "expected a function body");
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_super_call",
                             {adaptor.getBase(), adaptor.getConstructor(),
                              adaptor.getNewTarget(), adaptor.getReceiver(),
                              buffer, rt.constI64(rw, loc, values.size())}));
    return success();
  }
};

} // namespace

void populateClassPatterns(const TypeConverter &converter,
                           RewritePatternSet &patterns, Runtime &rt) {
  MLIRContext *ctx = patterns.getContext();
  patterns.add<RuntimeCallLowering<dyn::ClassParentOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::ClassCreateOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::ClassPrototypeOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::FunctionSetNameOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::ClassStaticKeyOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::ClassMethodOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::ClassFieldOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::ClassStaticOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::HomeSetOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::HomeGetOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::HomeBaseOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::PrivateHasOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::PrivateGetOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::PrivateSetOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::SuperGetOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::SuperSetOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::SuperDeleteOp>>(converter, ctx, rt);
  patterns.add<SuperCallLowering>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::ConstructorThisOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::ConstructorReturnOp>>(converter, ctx,
                                                              rt);
}
