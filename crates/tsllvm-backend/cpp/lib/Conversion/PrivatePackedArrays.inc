struct PrivatePackedArray {
  dyn::ArrayNewOp allocation;
  SmallVector<Operation *> initializers;
  SmallVector<Operation *> accesses;
  SmallVector<dyn::CheckInitOp> aliases;
  SmallVector<dyn::IsExceptionOp> checks;
};

// A literal's append blocks have a single entry path from the allocation.
// Dominance alone would allow the same append to run in a loop.
static bool followsAllocation(Operation *op, Operation *allocation) {
  llvm::SmallDenseSet<Block *, 8> visited;
  for (Block *block = op->getBlock(); block && visited.insert(block).second;
       block = block->getSinglePredecessor())
    if (block == allocation->getBlock())
      return true;
  return false;
}

static std::optional<PrivatePackedArray>
provePrivatePackedArray(dyn::ArrayNewOp allocation, const LoweringFacts &facts,
                        DominanceInfo &dominance) {
  if (!isa<func::FuncOp>(allocation->getParentOp()))
    return std::nullopt;
  PrivatePackedArray plan{allocation, {}, {}, {}, {}};
  SmallVector<Value> receivers{allocation.getResult()};
  while (!receivers.empty()) {
    Value receiver = receivers.pop_back_val();
    for (OpOperand &use : receiver.getUses()) {
      Operation *op = use.getOwner();
      if (op->getParentOp() != allocation->getParentOp() ||
          use.getOperandNumber() != 0)
        return std::nullopt;
      if (auto append = dyn_cast<dyn::ArrayAppendOp>(op)) {
        // Keep activation-local stack storage bounded. A short literal
        // also lets us check the order of all initialization writes.
        if (receiver != allocation.getResult() ||
            plan.initializers.size() == 32 ||
            !followsAllocation(op, allocation))
          return std::nullopt;
        auto proof = facts.get(append.getRight());
        if (!proof.is(ValueFacts::Kind::Number) || !proof.range)
          return std::nullopt;
        for (Operation *user : append->getUsers()) {
          auto check = dyn_cast<dyn::IsExceptionOp>(user);
          if (!check)
            return std::nullopt;
          plan.checks.push_back(check);
        }
        plan.initializers.push_back(op);
      } else if (auto check = dyn_cast<dyn::CheckInitOp>(op)) {
        plan.aliases.push_back(check);
        receivers.push_back(check.getResult());
      } else if (auto check = dyn_cast<dyn::IsExceptionOp>(op)) {
        plan.checks.push_back(check);
      } else if (isa<dyn::ObjectGetOp, dyn::ObjectSetOp>(op)) {
        plan.accesses.push_back(op);
      } else {
        return std::nullopt;
      }
    }
  }
  if (plan.initializers.empty() || plan.accesses.empty())
    return std::nullopt;
  for (auto [i, before] : llvm::enumerate(plan.initializers))
    for (auto after : llvm::drop_begin(plan.initializers, i + 1))
      if (!dominance.properlyDominates(before, after) &&
          !dominance.properlyDominates(after, before))
        return std::nullopt;
  llvm::sort(plan.initializers,
             [&](auto a, auto b) { return dominance.properlyDominates(a, b); });
  for (Operation *access : plan.accesses) {
    auto proof = facts.get(access->getOperand(1));
    if (!proof.is(ValueFacts::Kind::Number) || !proof.range ||
        proof.range->first < 0 ||
        static_cast<size_t>(proof.range->second) >= plan.initializers.size() ||
        !dominance.properlyDominates(plan.initializers.back(), access))
      return std::nullopt;
  }
  return plan;
}

static void
lowerPrivatePackedArray(const PrivatePackedArray &plan,
                        SmallVectorImpl<dyn::UnboxScalarOp> &unboxes) {
  auto allocation = plan.allocation;
  Location loc = allocation.getLoc();
  auto function = allocation->getParentOfType<func::FuncOp>();
  OpBuilder builder = OpBuilder::atBlockBegin(&function.front());
  Type pointer = LLVM::LLVMPointerType::get(builder.getContext());
  Type word = builder.getI32Type();
  Value count =
      arith::ConstantIntOp::create(builder, loc, plan.initializers.size(), 64);
  Value storage = LLVM::AllocaOp::create(builder, loc, pointer, word, count, 4);
  auto address = [&](Location at, Value index) {
    return LLVM::GEPOp::create(builder, at, pointer, word, storage,
                               ValueRange{index});
  };
  auto unbox = [&](Location at, Value value) {
    auto op = dyn::UnboxScalarOp::create(builder, at, word, value);
    unboxes.push_back(op);
    return op.getResult();
  };
  for (auto [index, initializer] : llvm::enumerate(plan.initializers)) {
    auto append = cast<dyn::ArrayAppendOp>(initializer);
    builder.setInsertionPoint(append);
    Location at = append.getLoc();
    Value offset = arith::ConstantIntOp::create(builder, at, index, 32);
    LLVM::StoreOp::create(builder, at, unbox(at, append.getRight()),
                          address(at, offset));
  }
  for (Operation *access : plan.accesses) {
    builder.setInsertionPoint(access);
    Location at = access->getLoc();
    Value slot = address(at, unbox(at, access->getOperand(1)));
    Value result;
    if (auto get = dyn_cast<dyn::ObjectGetOp>(access)) {
      Value element = LLVM::LoadOp::create(builder, at, word, slot);
      result = dyn::BoxScalarOp::create(builder, at, get.getResult().getType(),
                                        element, UnitAttr{});
    } else {
      result = cast<dyn::ObjectSetOp>(access).getValue();
      LLVM::StoreOp::create(builder, at, unbox(at, result), slot);
    }
    access->getResult(0).replaceAllUsesWith(result);
    access->erase();
  }
  for (auto check : plan.checks) {
    builder.setInsertionPoint(check);
    auto no = arith::ConstantIntOp::create(builder, check.getLoc(), 0, 1);
    check.getResult().replaceAllUsesWith(no.getResult());
    check.erase();
  }
  for (auto alias : llvm::reverse(plan.aliases))
    alias.erase();
  for (Operation *initializer : llvm::reverse(plan.initializers))
    initializer->erase();
  allocation.erase();
}

static FailureOr<bool>
scalarizePrivatePackedArrays(ModuleOp module, const BindingSlots &slots,
                             const LoweringFacts &facts,
                             std::optional<SlotControlFlow> &controlFlow,
                             SmallVectorImpl<dyn::UnboxScalarOp> &unboxes) {
  DominanceInfo dominance(module);
  SmallVector<PrivatePackedArray, 2> plans;
  llvm::DenseSet<Operation *> reads;
  module.walk([&](dyn::ArrayNewOp allocation) {
    if (auto plan = provePrivatePackedArray(allocation, facts, dominance)) {
      for (Operation *access : plan->accesses)
        if (isa<dyn::ObjectGetOp>(access))
          reads.insert(access);
      plans.push_back(std::move(*plan));
    }
  });
  if (plans.empty())
    return false;

  // Assume the planned reads have the proposed representation, then
  // verify every initializer and back-edge write under that assumption.
  // No assumption is used unless every plan in this solve validates.
  LoweringFacts packed;
  if (failed(packed.analyze(module, slots, controlFlow, reads)))
    return failure();
  auto isWord = [&](Value value) {
    auto proof = packed.get(value);
    return proof.is(ValueFacts::Kind::Number) && proof.range.has_value();
  };
  for (const auto &plan : plans)
    for (Operation *access : plan.accesses)
      if (auto set = dyn_cast<dyn::ObjectSetOp>(access);
          set && !isWord(set.getValue()))
        return false;
  for (const auto &plan : plans)
    lowerPrivatePackedArray(plan, unboxes);
  return true;
}
