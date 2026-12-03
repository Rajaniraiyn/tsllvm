namespace {

struct IteratorOpenLowering : RtPattern<dyn::IteratorOpenOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IteratorOpenOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    StringRef message = op.getMessage();
    Value storage;
    if (op.getPersistent()) {
      storage = LLVM::ZeroOp::create(rw, loc, rt.ptr());
    } else {
      auto function = op->getParentOfType<FunctionOpInterface>();
      if (!function)
        return rw.notifyMatchFailure(op, "expected a function body");
      OpBuilder::InsertionGuard guard(rw);
      rw.setInsertionPointToStart(&function.getFunctionBody().front());
      Value size = rt.constI64(rw, loc, TSLLVM_ITERATOR_RECORD_WORDS);
      storage = LLVM::AllocaOp::create(rw, loc, rt.ptr(), rt.i64(), size,
                                       /*alignment=*/8);
    }
    rw.replaceOp(op,
                 rt.call(rw, loc, "tsllvm_rt_iterator_open",
                         {adaptor.getSource(), rt.bytesPtr(rw, loc, message),
                          rt.constI64(rw, loc, message.size()), storage}));
    return success();
  }
};

} // namespace

void populateIteratorPatterns(const TypeConverter &converter,
                              RewritePatternSet &patterns, Runtime &rt) {
  MLIRContext *ctx = patterns.getContext();
  patterns.add<IteratorOpenLowering>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::InvokeSpreadOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::ConstructSpreadOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IteratorStepOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::RestOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::SuperSpreadOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IteratorDoneOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IteratorCloseOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IteratorCloseAbruptOp>>(converter, ctx,
                                                                rt);
  patterns.add<RuntimeCallLowering<dyn::IteratorCollectOp>>(converter, ctx, rt);
}
