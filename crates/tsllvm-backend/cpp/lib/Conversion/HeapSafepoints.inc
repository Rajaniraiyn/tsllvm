static bool loopMayAllocate(Block &header, DominanceInfo &dominance) {
  llvm::SmallPtrSet<Block *, 16> body{&header};
  SmallVector<Block *> work;
  for (Block *pred : header.getPredecessors())
    if (dominance.dominates(&header, pred))
      work.push_back(pred);
  if (work.empty())
    return false;

  while (!work.empty()) {
    Block *block = work.pop_back_val();
    if (!body.insert(block).second)
      continue;
    for (Block *pred : block->getPredecessors())
      if (dominance.dominates(&header, pred))
        work.push_back(pred);
  }
  for (Block *block : body)
    for (Operation &op : *block)
      if (isa<dyn::ObjectNewOp, dyn::ArrayNewOp, dyn::ClosureOp, dyn::CellOp>(
              op))
        return true;
  return false;
}

// The program entry has no JS caller whose native frame would need coverage.
// Only accept pointer representations with a known owner at a loop header.
void insertEntryHeapPolls(ModuleOp module) {
  auto entry = module.lookupSymbol<func::FuncOp>("tsjs_main");
  if (!entry || entry.isExternal() || entry.getNumArguments())
    return;
  DominanceInfo dominance(entry);
  SmallVector<Block *> headers;
  for (Block &block : entry.getBody())
    if (!block.isEntryBlock() && loopMayAllocate(block, dominance))
      headers.push_back(&block);
  if (headers.empty())
    return;

  Liveness liveness(entry);
  llvm::DenseMap<Value, unsigned> valueOrder;
  for (Block &block : entry.getBody()) {
    for (Value arg : block.getArguments())
      valueOrder.try_emplace(arg, valueOrder.size());
    for (Operation &op : block)
      for (Value result : op.getResults())
        valueOrder.try_emplace(result, valueOrder.size());
  }

  for (Block *header : headers) {
    SmallVector<Value> roots;
    const auto &liveIn = liveness.getLiveIn(header);
    roots.append(liveIn.begin(), liveIn.end());
    for (BlockArgument arg : header->getArguments())
      if (!arg.use_empty() && !liveIn.contains(arg))
        roots.push_back(arg);
    llvm::sort(roots, [&](Value lhs, Value rhs) {
      return valueOrder.lookup(lhs) < valueOrder.lookup(rhs);
    });

    SmallVector<Value> boxed, localSlots, raw;
    bool precise = true;
    for (Value root : roots) {
      Type type = root.getType();
      Operation *definition = root.getDefiningOp();
      if (isa<dyn::ValueType>(type)) {
        boxed.push_back(root);
      } else if (isa<dyn::RefType>(type)) {
        if (isa_and_nonnull<dyn::LocalOp>(definition))
          localSlots.push_back(root);
        else if (isa_and_nonnull<dyn::CellOp>(definition))
          raw.push_back(root);
        else if (!isa_and_nonnull<dyn::GlobalRefOp>(definition))
          precise = false;
      } else if (isa<LLVM::LLVMPointerType>(type) &&
                 isa_and_nonnull<dyn::StringRefLiteralOp, dyn::UnboxScalarOp>(
                     definition)) {
        raw.push_back(root);
      } else if (!isa<IntegerType, FloatType>(type)) {
        precise = false;
      }
    }
    if (!precise)
      continue;

    OpBuilder builder(header, header->begin());
    Location loc = header->front().getLoc();
    for (Value slot : localSlots)
      boxed.push_back(dyn::LoadOp::create(
          builder, loc, dyn::ValueType::get(module.getContext()), slot));
    boxed.append(raw.begin(), raw.end());
    dyn::HeapPollOp::create(builder, loc, boxed);
  }
}

namespace {

struct HeapPollLowering : RtPattern<dyn::HeapPollOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::HeapPollOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Block *start = op->getBlock();
    Block *resume = rw.splitBlock(start, Block::iterator(op));
    Block *collect = rw.createBlock(resume);
    rw.setInsertionPointToEnd(start);
    Value due = rt.call(rw, loc, "tsllvm_rt_heap_poll_due", rt.i32(), {});
    Value ready = LLVM::ICmpOp::create(rw, loc, LLVM::ICmpPredicate::ne, due,
                                       rt.constI32(rw, loc, 0));
    auto branch = LLVM::CondBrOp::create(rw, loc, ready, collect, ValueRange{},
                                         resume, ValueRange{});
    if (rt.options.coldPathWeights)
      branch.setBranchWeightsAttr(rw.getDenseI32ArrayAttr({1, 2000}));

    rw.setInsertionPointToEnd(collect);
    SmallVector<Value> boxed, raw;
    for (Value root : adaptor.getRoots()) {
      if (isa<LLVM::LLVMPointerType>(root.getType()))
        raw.push_back(LLVM::PtrToIntOp::create(rw, loc, rt.i64(), root));
      else
        boxed.push_back(root);
    }
    Value boxedCount = rt.constI64(rw, loc, boxed.size());
    Value rawCount = rt.constI64(rw, loc, raw.size());
    boxed.append(raw.begin(), raw.end());
    Value data = rt.stackArgs(rw, op, boxed);
    auto poll = rt.declare(rw, "tsllvm_rt_heap_poll", rt.voidTy(),
                           {rt.ptr(), rt.i64(), rt.i64()});
    poll.setColdAttr(rw.getUnitAttr());
    LLVM::CallOp::create(rw, loc, poll, ValueRange{data, boxedCount, rawCount});
    LLVM::BrOp::create(rw, loc, ValueRange{}, resume);
    rw.eraseOp(op);
    return success();
  }
};

} // namespace

void populateHeapSafepointPatterns(const TypeConverter &converter,
                                   RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<HeapPollLowering>(converter, patterns.getContext(), rt);
}
