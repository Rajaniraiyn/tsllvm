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
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_super_call", rt.i64(),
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
  patterns.add<RuntimeCallLowering<dyn::ClassParentOp>>(
      converter, ctx, rt, "tsllvm_rt_class_parent");
  patterns.add<RuntimeCallLowering<dyn::ClassCreateOp>>(
      converter, ctx, rt, "tsllvm_rt_class_create");
  patterns.add<RuntimeCallLowering<dyn::ClassPrototypeOp>>(
      converter, ctx, rt, "tsllvm_rt_class_prototype");
  patterns.add<RuntimeCallLowering<dyn::FunctionSetNameOp>>(
      converter, ctx, rt, "tsllvm_rt_function_set_name");
  patterns.add<RuntimeCallLowering<dyn::ClassStaticKeyOp>>(
      converter, ctx, rt, "tsllvm_rt_class_static_key");
  patterns.add<
      RuntimeCallLowering<dyn::ClassMethodOp, &dyn::ClassMethodOp::getMode>>(
      converter, ctx, rt, "tsllvm_rt_class_method");
  patterns
      .add<RuntimeCallLowering<dyn::ClassFieldOp, &dyn::ClassFieldOp::getMode>>(
          converter, ctx, rt, "tsllvm_rt_class_field");
  patterns.add<
      RuntimeCallLowering<dyn::ClassStaticOp, &dyn::ClassStaticOp::getMode>>(
      converter, ctx, rt, "tsllvm_rt_class_static");
  patterns.add<RuntimeCallLowering<dyn::HomeSetOp>>(converter, ctx, rt,
                                                    "tsllvm_rt_home_set");
  patterns.add<RuntimeCallLowering<dyn::HomeGetOp>>(converter, ctx, rt,
                                                    "tsllvm_rt_home_get");
  patterns.add<RuntimeCallLowering<dyn::HomeBaseOp>>(converter, ctx, rt,
                                                     "tsllvm_rt_home_base");
  patterns.add<RuntimeCallLowering<dyn::PrivateHasOp>>(converter, ctx, rt,
                                                       "tsllvm_rt_private_has");
  patterns.add<RuntimeCallLowering<dyn::PrivateGetOp>>(converter, ctx, rt,
                                                       "tsllvm_rt_private_get");
  patterns.add<RuntimeCallLowering<dyn::PrivateSetOp>>(converter, ctx, rt,
                                                       "tsllvm_rt_private_set");
  patterns.add<RuntimeCallLowering<dyn::SuperGetOp>>(converter, ctx, rt,
                                                     "tsllvm_rt_super_get");
  patterns.add<RuntimeCallLowering<dyn::SuperSetOp, &dyn::SuperSetOp::getMode>>(
      converter, ctx, rt, "tsllvm_rt_super_set");
  patterns.add<RuntimeCallLowering<dyn::SuperDeleteOp>>(
      converter, ctx, rt, "tsllvm_rt_super_delete");
  patterns.add<SuperCallLowering>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::ConstructorThisOp>>(
      converter, ctx, rt, "tsllvm_rt_constructor_this");
  patterns.add<RuntimeCallLowering<dyn::ConstructorReturnOp>>(
      converter, ctx, rt, "tsllvm_rt_constructor_return");
}
