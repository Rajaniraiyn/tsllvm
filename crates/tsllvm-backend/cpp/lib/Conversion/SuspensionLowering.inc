struct FrameCreateLowering : RtPattern<dyn::FrameCreateOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::FrameCreateOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value entry =
        LLVM::AddressOfOp::create(rw, loc, rt.ptr(), op.getEntryAttr());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_frame_create", rt.i64(),
                             {adaptor.getFunction(), entry,
                              rt.constI64(rw, loc, op.getLayout().size())}));
    return success();
  }
};

struct FrameRefLowering : RtPattern<dyn::FrameRefOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::FrameRefOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_frame_ref", rt.ptr(),
                             {adaptor.getOwner()}));
    return success();
  }
};

struct FrameSaveLowering : RtPattern<dyn::FrameSaveOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::FrameSaveOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value bits = adaptor.getValue();
    if (isa<LLVM::LLVMPointerType>(bits.getType()))
      bits = LLVM::PtrToIntOp::create(rw, loc, rt.i64(), bits);
    else if (bits.getType().isF64())
      bits = LLVM::BitcastOp::create(rw, loc, rt.i64(), bits);
    else if (bits.getType() != rt.i64())
      bits = LLVM::ZExtOp::create(rw, loc, rt.i64(), bits);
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
    if (isa<LLVM::LLVMPointerType>(type))
      bits = LLVM::IntToPtrOp::create(rw, loc, type, bits);
    else if (type.isF64())
      bits = LLVM::BitcastOp::create(rw, loc, type, bits);
    else if (type != rt.i64())
      bits = LLVM::TruncOp::create(rw, loc, type, bits);
    rw.replaceOp(op, bits);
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

struct NumberUnboxLowering : RtPattern<dyn::NumberUnboxOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::NumberUnboxOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_number_unbox",
                             rw.getF64Type(), {adaptor.getNumber()}));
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
  patterns.add<FrameCreateLowering, FrameRefLowering, FrameSaveLowering,
               FrameRestoreLowering, FrameSuspendLowering, NumberUnboxLowering,
               GeneratorFoldGuardLowering>(converter, ctx, rt);
  patterns.add<ObjectLowering<dyn::NumberBoxOp>>(converter, ctx, rt,
                                                 "tsllvm_rt_number_box");
  patterns.add<ObjectLowering<dyn::GeneratorFunctionOp>>(
      converter, ctx, rt, "tsllvm_rt_generator_function");
  patterns.add<ObjectLowering<dyn::DelegateStepOp>>(converter, ctx, rt,
                                                    "tsllvm_rt_delegate_step");
}
