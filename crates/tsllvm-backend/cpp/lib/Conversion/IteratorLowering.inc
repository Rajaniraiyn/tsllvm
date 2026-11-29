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

struct IteratorStepLowering : RtPattern<dyn::IteratorStepOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IteratorStepOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_iterator_step", rt.i64(),
                             {adaptor.getRecord(),
                              rt.constI64(rw, loc, op.getReadValue())}));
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

struct RestLowering : RtPattern<dyn::RestOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::RestOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_rest", rt.i64(),
                             {adaptor.getArgs(), adaptor.getCount(),
                              rt.constI64(rw, loc, op.getStart())}));
    return success();
  }
};

static void addIteratorLowering(RewritePatternSet &patterns,
                                const TypeConverter &converter,
                                MLIRContext *ctx, Runtime &rt) {
  patterns.add<IteratorOpenLowering, IteratorStepLowering, RestLowering,
               SpreadCallLowering<dyn::InvokeSpreadOp>,
               SpreadCallLowering<dyn::ConstructSpreadOp>>(converter, ctx, rt);
  patterns.add<ObjectLowering<dyn::SuperSpreadOp>>(converter, ctx, rt,
                                                   "tsllvm_rt_super_spread");
  patterns.add<ObjectLowering<dyn::IteratorDoneOp>>(converter, ctx, rt,
                                                    "tsllvm_rt_iterator_done");
  patterns.add<ObjectLowering<dyn::IteratorCloseOp>>(
      converter, ctx, rt, "tsllvm_rt_iterator_close");
  patterns.add<ObjectLowering<dyn::IteratorCloseAbruptOp>>(
      converter, ctx, rt, "tsllvm_rt_iterator_close_abrupt");
  patterns.add<ObjectLowering<dyn::IteratorCollectOp>>(
      converter, ctx, rt, "tsllvm_rt_iterator_collect");
}
