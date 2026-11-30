struct DisposalOpenLowering : RtPattern<dyn::DisposalOpenOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::DisposalOpenOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value storage;
    if (op.getPersistent()) {
      storage = LLVM::ZeroOp::create(rw, loc, rt.ptr());
    } else {
      auto function = op->getParentOfType<FunctionOpInterface>();
      if (!function)
        return rw.notifyMatchFailure(op, "expected a function body");
      OpBuilder::InsertionGuard guard(rw);
      rw.setInsertionPointToStart(&function.getFunctionBody().front());
      storage = LLVM::AllocaOp::create(rw, loc, rt.ptr(), rt.ptr(),
                                       rt.constI64(rw, loc, 1), 8);
    }
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_disposal_scope_open", rt.ptr(),
                             {storage}));
    return success();
  }
};

struct DisposalCloseLowering : RtPattern<dyn::DisposalCloseOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::DisposalCloseOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    rw.replaceOp(op,
                 rt.call(rw, loc, "tsllvm_rt_disposal_scope_close", rt.i64(),
                         {adaptor.getStack(), adaptor.getPendingThrow(),
                          rt.constI64(rw, loc, op.getHasPendingThrow()),
                          rt.constI64(rw, loc, op.getPersistent())}));
    return success();
  }
};

static void addDisposalLowering(RewritePatternSet &patterns,
                                const TypeConverter &converter,
                                MLIRContext *ctx, Runtime &rt) {
  patterns.add<DisposalOpenLowering, DisposalCloseLowering>(converter, ctx, rt);
  patterns.add<ObjectLowering<dyn::DisposalAddOp>>(
      converter, ctx, rt, "tsllvm_rt_disposal_scope_add");
}
