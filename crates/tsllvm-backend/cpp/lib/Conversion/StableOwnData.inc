// Group constant-key reads that share the same receiver SSA value. Each
// group starts with a read that dominates its repeated uses, so its proof
// observes the receiver after any preceding integrity transition.
static void reuseStableOwnData(ModuleOp module) {
  struct Projection {
    dyn::ObjectGetOp first;
    SmallVector<dyn::ObjectGetOp> repeated;
  };

  SmallVector<Projection> projections;
  module.walk([&](func::FuncOp function) {
    llvm::MapVector<std::pair<Value, StringAttr>, SmallVector<dyn::ObjectGetOp>>
        groups;
    function.walk([&](dyn::ObjectGetOp read) {
      if (auto key = read.getRight().getDefiningOp<dyn::StringOp>())
        groups[{read.getLeft(), key.getValueAttr()}].push_back(read);
    });

    DominanceInfo dominance(function);
    for (auto &group : groups) {
      auto &reads = group.second;
      if (reads.size() < 2)
        continue;
      auto first = reads.front();
      if (!dominance.isReachableFromEntry(first->getBlock()))
        continue;
      Projection projection{first, {}};
      for (auto read : llvm::drop_begin(reads))
        if (dominance.dominates(first.getOperation(), read.getOperation()))
          projection.repeated.push_back(read);
      if (!projection.repeated.empty())
        projections.push_back(std::move(projection));
    }
  });

  IRRewriter rw(module.getContext());
  for (auto &projection : projections) {
    auto first = projection.first;
    rw.setInsertionPoint(first);
    auto proof = dyn::StableOwnDataOp::create(
        rw, first.getLoc(), first.getType(), rw.getI1Type(), first.getLeft(),
        first.getRight());
    if (first->hasAttr("readonly_hint"))
      if (auto slot = first->getAttrOfType<IntegerAttr>("hinted_slot"))
        proof->setAttr("dyn.hinted_slot", slot);

    auto guard = [&](dyn::ObjectGetOp read) {
      Location loc = read.getLoc();
      Block *entry = read->getBlock();
      Block *miss = rw.splitBlock(entry, read->getIterator());
      Block *join = rw.splitBlock(miss, std::next(read->getIterator()));
      BlockArgument result = join->addArgument(read.getType(), loc);
      read.getResult().replaceAllUsesWith(result);

      rw.setInsertionPointToEnd(miss);
      cf::BranchOp::create(rw, loc, join, ValueRange{read.getResult()});
      rw.setInsertionPointToEnd(entry);
      cf::CondBranchOp::create(rw, loc, proof.getValid(), join,
                               ValueRange{proof.getValue()}, miss,
                               ValueRange{});
    };
    guard(first);
    for (auto read : projection.repeated)
      guard(read);
  }
}

struct StableOwnDataLowering : RtPattern<dyn::StableOwnDataOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::StableOwnDataOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value hole = rt.constI64(rw, loc, rt.immediate(TSV_IMM_HOLE));
    Value value = hole;
    if (!rt.options.forceIntrinsicMiss) {
      if (auto slot = op->getAttrOfType<IntegerAttr>("dyn.hinted_slot"))
        value =
            CALL_LAYOUT(tsllvm_rt_stable_own_data_hinted, adaptor.getObject(),
                        adaptor.getKey(), rt.constI64(rw, loc, slot.getInt()));
      else
        value = CALL_LAYOUT(tsllvm_rt_stable_own_data, adaptor.getObject(),
                            adaptor.getKey());
    }
    Value valid =
        LLVM::ICmpOp::create(rw, loc, LLVM::ICmpPredicate::ne, value, hole);
    rw.replaceOp(op, ValueRange{value, valid});
    return success();
  }
};
