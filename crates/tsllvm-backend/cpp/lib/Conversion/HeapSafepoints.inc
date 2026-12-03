namespace {

static SmallVector<Value> heapRootArguments(Runtime &rt, OpBuilder &builder,
                                            Operation *op, ValueRange roots) {
  Location loc = op->getLoc();
  SmallVector<Value> boxed, raw;
  for (Value root : roots) {
    if (isa<LLVM::LLVMPointerType>(root.getType()))
      raw.push_back(LLVM::PtrToIntOp::create(builder, loc, rt.i64(), root));
    else
      boxed.push_back(root);
  }
  Value boxedCount = rt.constI64(builder, loc, boxed.size());
  Value rawCount = rt.constI64(builder, loc, raw.size());
  llvm::append_range(boxed, raw);
  return {rt.stackArgs(builder, op, boxed), boxedCount, rawCount};
}

struct HeapRootsPushLowering : RtPattern<dyn::HeapRootsPushOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::HeapRootsPushOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto parent = op->getParentOfType<FunctionOpInterface>();
    Value range;
    {
      OpBuilder::InsertionGuard guard(rw);
      rw.setInsertionPointToStart(&parent.getFunctionBody().front());
      range = LLVM::AllocaOp::create(
          rw, loc, rt.ptr(), rw.getI8Type(),
          rt.constI64(rw, loc, sizeof(tsheap_frame_roots)),
          alignof(tsheap_frame_roots));
    }
    auto args = heapRootArguments(rt, rw, op, adaptor.getRoots());
    args.insert(args.begin(), range);
    rt.call(rw, loc, "tsllvm_rt_heap_push_frame", args);
    rw.replaceOp(op, range);
    return success();
  }
};

struct HeapRootsPopLowering : RtPattern<dyn::HeapRootsPopOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::HeapRootsPopOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    rt.call(rw, loc, "tsllvm_rt_heap_pop_frame", {adaptor.getRange()});
    rw.eraseOp(op);
    return success();
  }
};

struct HeapPollLowering : RtPattern<dyn::HeapPollOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::HeapPollOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Block *start = op->getBlock();
    Block *resume = rw.splitBlock(start, Block::iterator(op));
    Block *collect = rw.createBlock(resume);
    rw.setInsertionPointToEnd(start);
    Value due = adaptor.getFrame()
                    ? rt.call(rw, loc, "tsllvm_rt_heap_resume_poll_due",
                              {adaptor.getFrame()})
                    : rt.call(rw, loc, "tsllvm_rt_heap_poll_due", {});
    Value ready = LLVM::ICmpOp::create(rw, loc, LLVM::ICmpPredicate::ne, due,
                                       rt.constI32(rw, loc, 0));
    auto branch = LLVM::CondBrOp::create(rw, loc, ready, collect, ValueRange{},
                                         resume, ValueRange{});
    if (rt.options.coldPathWeights)
      branch.setBranchWeightsAttr(rw.getDenseI32ArrayAttr({1, 2000}));

    rw.setInsertionPointToEnd(collect);
    auto args = heapRootArguments(rt, rw, op, adaptor.getRoots());
    rt.call(rw, loc, "tsllvm_rt_heap_poll", args);
    LLVM::BrOp::create(rw, loc, ValueRange{}, resume);
    rw.eraseOp(op);
    return success();
  }
};

} // namespace

void populateHeapSafepointPatterns(const TypeConverter &converter,
                                   RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<HeapPollLowering, HeapRootsPushLowering, HeapRootsPopLowering>(
      converter, patterns.getContext(), rt);
}
