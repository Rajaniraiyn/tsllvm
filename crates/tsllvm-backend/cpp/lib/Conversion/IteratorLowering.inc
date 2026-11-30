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
                 rt.call(rw, loc, "tsllvm_rt_iterator_open", rt.ptr(),
                         {adaptor.getSource(), rt.bytesPtr(rw, loc, message),
                          rt.constI64(rw, loc, message.size()), storage}));
    return success();
  }
};

template <typename Op> struct SpreadCallLowering : RtPattern<Op> {
  using RtPattern<Op>::RtPattern;
  using RtPattern<Op>::rt;
  using typename RtPattern<Op>::OpAdaptor;

  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    StringRef label = op.getLabel();
    SmallVector<Value> arguments(adaptor.getOperands());
    arguments.push_back(rt.bytesPtr(rw, loc, label));
    arguments.push_back(rt.constI64(rw, loc, label.size()));
    StringRef entry = std::is_same_v<Op, dyn::InvokeSpreadOp>
                          ? "tsllvm_rt_invoke_spread"
                          : "tsllvm_rt_construct_spread";
    rw.replaceOp(op, rt.call(rw, loc, entry, rt.i64(), arguments));
    return success();
  }
};

static void addIteratorLowering(RewritePatternSet &patterns,
                                const TypeConverter &converter,
                                MLIRContext *ctx, Runtime &rt) {
  patterns.add<IteratorOpenLowering, SpreadCallLowering<dyn::InvokeSpreadOp>,
               SpreadCallLowering<dyn::ConstructSpreadOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IteratorStepOp,
                                   &dyn::IteratorStepOp::getReadValue>>(
      converter, ctx, rt, "tsllvm_rt_iterator_step");
  patterns.add<RuntimeCallLowering<dyn::RestOp, &dyn::RestOp::getStart>>(
      converter, ctx, rt, "tsllvm_rt_rest");
  patterns.add<RuntimeCallLowering<dyn::SuperSpreadOp>>(
      converter, ctx, rt, "tsllvm_rt_super_spread");
  patterns.add<RuntimeCallLowering<dyn::IteratorDoneOp>>(
      converter, ctx, rt, "tsllvm_rt_iterator_done");
  patterns.add<RuntimeCallLowering<dyn::IteratorCloseOp>>(
      converter, ctx, rt, "tsllvm_rt_iterator_close");
  patterns.add<RuntimeCallLowering<dyn::IteratorCloseAbruptOp>>(
      converter, ctx, rt, "tsllvm_rt_iterator_close_abrupt");
  patterns.add<RuntimeCallLowering<dyn::IteratorCollectOp>>(
      converter, ctx, rt, "tsllvm_rt_iterator_collect");
}
