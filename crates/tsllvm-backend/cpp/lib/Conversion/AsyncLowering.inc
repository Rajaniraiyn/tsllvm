struct AwaitPristineLowering : RtPattern<dyn::AwaitPristineOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::AwaitPristineOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    if (rt.forceIntrinsicMiss)
      rw.replaceOp(op, rt.constI64(rw, loc, rt.immediate(TSV_IMM_FALSE)));
    else
      rw.replaceOp(op,
                   rt.call(rw, loc, "tsllvm_rt_await_pristine", rt.i64(), {}));
    return success();
  }
};

struct ImportModuleLowering : RtPattern<dyn::ImportModuleOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::ImportModuleOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value loader =
        LLVM::AddressOfOp::create(rw, loc, rt.ptr(), op.getLoaderAttr());
    Value ns = LLVM::AddressOfOp::create(rw, loc, rt.ptr(),
                                         op.getNamespaceEntryAttr());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_import_module", rt.i64(),
                             {loader, ns, adaptor.getStatus(),
                              rt.constI64(rw, loc, op.getDepth())}));
    return success();
  }
};

struct ImportBuiltinLowering : RtPattern<dyn::ImportBuiltinOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::ImportBuiltinOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value ns = LLVM::AddressOfOp::create(rw, loc, rt.ptr(),
                                         op.getNamespaceEntryAttr());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_import_builtin", rt.i64(),
                             {ns, adaptor.getInitialized()}));
    return success();
  }
};

struct AsyncIteratorOpenLowering : RtPattern<dyn::AsyncIteratorOpenOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::AsyncIteratorOpenOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    StringRef message = op.getMessage();
    rw.replaceOp(op,
                 rt.call(rw, loc, "tsllvm_rt_async_iterator_open", rt.ptr(),
                         {adaptor.getSource(), rt.bytesPtr(rw, loc, message),
                          rt.constI64(rw, loc, message.size())}));
    return success();
  }
};

struct AsyncGeneratorFrameRefLowering
    : RtPattern<dyn::AsyncGeneratorFrameRefOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::AsyncGeneratorFrameRefOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op,
                 rt.call(rw, op.getLoc(), "tsllvm_rt_async_generator_frame_ref",
                         rt.ptr(), {adaptor.getOwner()}));
    return success();
  }
};

struct AsyncGeneratorCreateLowering : RtPattern<dyn::AsyncGeneratorCreateOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::AsyncGeneratorCreateOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto edges = frameEdges(rt, rw, op, op.getLayout());
    if (failed(edges))
      return failure();
    Value entry =
        LLVM::AddressOfOp::create(rw, loc, rt.ptr(), op.getEntryAttr());
    rw.replaceOp(op,
                 rt.call(rw, loc, "tsllvm_rt_async_generator_create", rt.i64(),
                         {adaptor.getFunction(), entry,
                          rt.constI64(rw, loc, op.getLayout().size()),
                          *edges}));
    return success();
  }
};

struct AsyncFrameLowering : RtPattern<dyn::AsyncFrameOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::AsyncFrameOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto edges = frameEdges(rt, rw, op, op.getLayout());
    if (failed(edges))
      return failure();
    Value entry =
        LLVM::AddressOfOp::create(rw, loc, rt.ptr(), op.getEntryAttr());
    rw.replaceOp(op,
                 rt.call(rw, loc, "tsllvm_rt_async_frame", rt.ptr(),
                         {entry, rt.constI64(rw, loc, op.getLayout().size()),
                          *edges}));
    return success();
  }
};

struct AsyncParkLowering : RtPattern<dyn::AsyncParkOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::AsyncParkOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    StringRef park = op.getGenerator() ? "tsllvm_rt_async_generator_park"
                                       : "tsllvm_rt_async_park";
    rw.replaceOp(op, rt.call(rw, loc, park, rt.i64(),
                             {adaptor.getFrame(), adaptor.getValue(),
                              rt.constI64(rw, loc, op.getState())}));
    return success();
  }
};

struct AsyncInstallLowering : RtPattern<dyn::AsyncInstallOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::AsyncInstallOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rt.call(rw, op.getLoc(), "tsllvm_rt_async_install", rt.voidTy(), {});
    rw.eraseOp(op);
    return success();
  }
};

struct AsyncDrainLowering : RtPattern<dyn::AsyncDrainOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::AsyncDrainOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    rt.call(rw, loc, "tsllvm_rt_async_drain", rt.voidTy(),
            {rt.constI64(rw, loc, op.getModule())});
    rw.eraseOp(op);
    return success();
  }
};

static void addAsyncLowering(RewritePatternSet &patterns,
                             const TypeConverter &converter, MLIRContext *ctx,
                             Runtime &rt) {
  patterns
      .add<AwaitPristineLowering, ImportModuleLowering, ImportBuiltinLowering,
           AsyncIteratorOpenLowering, AsyncGeneratorFrameRefLowering,
           AsyncGeneratorCreateLowering, AsyncFrameLowering, AsyncParkLowering,
           AsyncInstallLowering, AsyncDrainLowering>(converter, ctx, rt);
  patterns.add<ObjectLowering<dyn::AsyncGeneratorFunctionOp>>(
      converter, ctx, rt, "tsllvm_rt_async_generator_function");
  patterns.add<ObjectLowering<dyn::AsyncRunOp>>(converter, ctx, rt,
                                                "tsllvm_rt_async_run");
  patterns.add<ObjectLowering<dyn::AwaitPrepareOp>>(converter, ctx, rt,
                                                    "tsllvm_rt_await_prepare");
  patterns.add<ObjectLowering<dyn::AsyncFunctionOp>>(
      converter, ctx, rt, "tsllvm_rt_async_function");
  patterns.add<ObjectLowering<dyn::AsyncIteratorNextOp>>(
      converter, ctx, rt, "tsllvm_rt_async_iterator_next");
  patterns.add<ObjectLowering<dyn::AsyncIteratorCloseOp>>(
      converter, ctx, rt, "tsllvm_rt_async_iterator_close");
  patterns.add<ObjectLowering<dyn::AsyncIteratorCloseNeededOp>>(
      converter, ctx, rt, "tsllvm_rt_async_iterator_close_needed");
  patterns.add<ObjectLowering<dyn::AsyncIteratorResultOp>>(
      converter, ctx, rt, "tsllvm_rt_async_iterator_result");
  patterns.add<ObjectLowering<dyn::ImportStringOp>>(converter, ctx, rt,
                                                    "tsllvm_rt_import_string");
  patterns.add<ObjectLowering<dyn::AsyncRejectedOp>>(
      converter, ctx, rt, "tsllvm_rt_async_rejected");
  patterns.add<ObjectLowering<dyn::ImportMissingOp>>(
      converter, ctx, rt, "tsllvm_rt_import_missing");
  patterns.add<ObjectLowering<dyn::AsyncDelegateOp>>(
      converter, ctx, rt, "tsllvm_rt_async_delegate");
  patterns.add<ObjectLowering<dyn::AsyncDelegateActionOp>>(
      converter, ctx, rt, "tsllvm_rt_async_delegate_action");
}
