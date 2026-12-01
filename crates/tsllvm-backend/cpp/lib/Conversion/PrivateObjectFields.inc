struct PrivateField {
  dyn::ObjectDefineOp definition;
  SmallVector<Operation *> accesses;
  SmallVector<dyn::CheckInitOp> aliases;
};

// A single own data definition fixes this field's descriptor for the
// lifetime of the allocation. Every use must either access that field
// or check the already-initialized receiver.
static std::optional<PrivateField>
provePrivateField(dyn::ObjectNewOp allocation) {
  Value object = allocation.getResult();
  if (!object.hasOneUse())
    return std::nullopt;
  auto definition = dyn_cast<dyn::ObjectDefineOp>(*object.getUsers().begin());
  if (!definition || definition.getObject() != object || definition.getMode())
    return std::nullopt;
  auto key = definition.getKey().getDefiningOp<dyn::StringOp>();
  if (!key)
    return std::nullopt;

  auto sameKey = [&](Value candidate) {
    auto literal = candidate.getDefiningOp<dyn::StringOp>();
    return literal && literal.getValueAttr() == key.getValueAttr();
  };
  PrivateField plan{definition, {}, {}};
  SmallVector<Value> receivers{definition.getResult()};
  while (!receivers.empty()) {
    Value receiver = receivers.pop_back_val();
    for (OpOperand &use : receiver.getUses()) {
      Operation *op = use.getOwner();
      if (op->getParentOp() != allocation->getParentOp() ||
          use.getOperandNumber() != 0)
        return std::nullopt;
      if (auto check = dyn_cast<dyn::CheckInitOp>(op)) {
        plan.aliases.push_back(check);
        receivers.push_back(check.getResult());
        continue;
      }
      if (auto get = dyn_cast<dyn::ObjectGetOp>(op)) {
        if (!sameKey(get.getRight()))
          return std::nullopt;
      } else if (auto set = dyn_cast<dyn::ObjectSetOp>(op)) {
        if (!sameKey(set.getKey()))
          return std::nullopt;
      } else if (!isa<dyn::IsExceptionOp>(op)) {
        return std::nullopt;
      }
      plan.accesses.push_back(op);
    }
  }
  if (plan.accesses.empty())
    return std::nullopt;
  return plan;
}

static void scalarizePrivateObjectFields(ModuleOp module,
                                         const DataLayout &dl) {
  SmallVector<PromotableAllocationOpInterface> slots;
  SmallVector<dyn::ObjectNewOp> allocations;
  module.walk(
      [&](dyn::ObjectNewOp allocation) { allocations.push_back(allocation); });
  OpBuilder builder(module.getContext());
  for (dyn::ObjectNewOp allocation : allocations) {
    auto fn = dyn_cast<func::FuncOp>(allocation->getParentOp());
    if (!fn)
      continue;
    auto plan = provePrivateField(allocation);
    if (!plan)
      continue;

    llvm::SmallPtrSet<Operation *, 4> keyLiterals{
        plan->definition.getKey().getDefiningOp()};
    builder.setInsertionPointToStart(&fn.front());
    auto slot = dyn::LocalOp::create(builder, allocation.getLoc(),
                                     dyn::RefType::get(module.getContext()));
    slots.push_back(cast<PromotableAllocationOpInterface>(slot.getOperation()));
    auto write = [&](Operation *site, Value value) {
      dyn::StoreOp::create(builder, site->getLoc(), value, slot.getRef(),
                           dyn::HintAttr{});
    };
    builder.setInsertionPoint(plan->definition);
    // Keep the initializer here even when the allocation runs in a loop.
    write(plan->definition, plan->definition.getValue());
    for (Operation *op : plan->accesses) {
      builder.setInsertionPoint(op);
      Value result;
      if (auto get = dyn_cast<dyn::ObjectGetOp>(op)) {
        keyLiterals.insert(get.getRight().getDefiningOp());
        result = dyn::LoadOp::create(builder, get.getLoc(),
                                     get.getResult().getType(), slot.getRef());
      } else if (auto set = dyn_cast<dyn::ObjectSetOp>(op)) {
        keyLiterals.insert(set.getKey().getDefiningOp());
        result = set.getValue();
        write(op, result);
      } else {
        result = arith::ConstantIntOp::create(builder, op->getLoc(), 0, 1);
      }
      op->getResult(0).replaceAllUsesWith(result);
      op->erase();
    }
    for (auto alias : llvm::reverse(plan->aliases))
      alias.erase();
    plan->definition.erase();
    allocation.erase();
    for (Operation *key : keyLiterals)
      if (isOpTriviallyDead(key))
        key->erase();
  }
  if (!slots.empty()) {
    DominanceInfo dominance(module);
    (void)tryToPromoteMemorySlots(slots, builder, dl, dominance);
  }
}
