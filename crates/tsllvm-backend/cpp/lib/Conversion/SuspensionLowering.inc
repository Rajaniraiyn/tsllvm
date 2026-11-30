struct FrameCreateLowering : RtPattern<dyn::FrameCreateOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::FrameCreateOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto edges = frameEdges(rt, rw, op, op.getLayout());
    if (failed(edges))
      return failure();
    Value entry =
        LLVM::AddressOfOp::create(rw, loc, rt.ptr(), op.getEntryAttr());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_frame_create", rt.i64(),
                             {adaptor.getFunction(), entry,
                              rt.constI64(rw, loc, op.getLayout().size()),
                              *edges}));
    return success();
  }
};

struct FrameSaveLowering : RtPattern<dyn::FrameSaveOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::FrameSaveOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value bits = nativeSlotBits(rw, loc, adaptor.getValue(), rt);
    rt.call(rw, loc, "tsllvm_rt_frame_store", rt.voidTy(),
            {adaptor.getFrame(), rt.constI64(rw, loc, op.getSlot()), bits});
    rw.eraseOp(op);
    return success();
  }
};

struct FrameRestoreLowering : RtPattern<dyn::FrameRestoreOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::FrameRestoreOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Type type = getTypeConverter()->convertType(op.getResult().getType());
    Value bits =
        rt.call(rw, loc, "tsllvm_rt_frame_load", rt.i64(),
                {adaptor.getFrame(), rt.constI64(rw, loc, op.getSlot())});
    rw.replaceOp(op, fromNativeSlotBits(rw, loc, bits, type));
    return success();
  }
};

struct FrameSuspendLowering : RtPattern<dyn::FrameSuspendOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::FrameSuspendOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    rw.replaceOp(
        op,
        rt.call(rw, loc, "tsllvm_rt_frame_suspend", rt.i64(),
                {adaptor.getFrame(), rt.constI64(rw, loc, op.getState()),
                 adaptor.getValue(), rt.constI64(rw, loc, op.getTransfer())}));
    return success();
  }
};

struct GeneratorFoldGuardLowering : RtPattern<dyn::GeneratorFoldGuardOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::GeneratorFoldGuardOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    if (rt.forceIntrinsicMiss)
      rw.replaceOp(op, rt.constI64(rw, loc, rt.immediate(TSV_IMM_FALSE)));
    else
      rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_generator_fold_guard",
                               rt.i64(), adaptor.getOperands()));
    return success();
  }
};

static void addSuspensionLowering(RewritePatternSet &patterns,
                                  const TypeConverter &converter,
                                  MLIRContext *ctx, Runtime &rt) {
  patterns.add<FrameCreateLowering, FrameSaveLowering, FrameRestoreLowering,
               FrameSuspendLowering, GeneratorFoldGuardLowering>(converter, ctx,
                                                                 rt);
  patterns.add<RuntimeCallLowering<dyn::FrameRefOp>>(converter, ctx, rt,
                                                     "tsllvm_rt_frame_ref");
  patterns.add<RuntimeCallLowering<dyn::NumberUnboxOp>>(
      converter, ctx, rt, "tsllvm_rt_number_unbox");
  patterns.add<RuntimeCallLowering<dyn::NumberBoxOp>>(converter, ctx, rt,
                                                      "tsllvm_rt_number_box");
  patterns.add<RuntimeCallLowering<dyn::GeneratorFunctionOp>>(
      converter, ctx, rt, "tsllvm_rt_generator_function");
  patterns.add<RuntimeCallLowering<dyn::DelegateStepOp>>(
      converter, ctx, rt, "tsllvm_rt_delegate_step");
}
