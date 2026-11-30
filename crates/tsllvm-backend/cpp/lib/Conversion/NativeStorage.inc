// Move allocation to the first write when the default binding state could
// not have been read or exposed. The proof is independent of its value type.
static void fuseCellInitialization(ModuleOp module) {
  DominanceInfo dominance(module);
  SmallVector<std::pair<dyn::CellOp, dyn::StoreOp>> plans;
  module.walk([&](dyn::CellOp cell) {
    if (!isa_and_nonnull<dyn::HoleOp, dyn::UndefinedOp>(
            cell.getInitial().getDefiningOp()))
      return;
    for (Operation *user : cell.getRef().getUsers()) {
      auto store = dyn_cast<dyn::StoreOp>(user);
      if (!store)
        continue;
      if (!llvm::all_of(cell.getRef().getUsers(),
                        [&](Operation *use) {
                          return dominance.dominates(store, use);
                        }) ||
          cellWriteRepeats(cell, store))
        continue;
      plans.push_back({cell, store});
      break;
    }
  });
  for (auto [cell, store] : plans) {
    OpBuilder builder(store);
    Value initialized = dyn::CellOp::create(
        builder, cell.getLoc(), cell.getRef().getType(), store.getValue());
    cell.getRef().replaceAllUsesWith(initialized);
    store.erase();
    cell.erase();
  }
}

class NativeStorage {
public:
  NativeStorage(ModuleOp module, const BindingSlots &slots,
                const LoweringFacts &facts) {
    MLIRContext *ctx = module.getContext();
    auto select = [&](Value initial, auto &&writes) -> Type {
      ValueFacts joined = facts.get(initial);
      for (Value write : writes) {
        ValueFacts value = facts.get(write);
        if (!value.isOrdinary())
          return {};
        joined = ValueFacts::join(joined, value);
      }
      using Kind = ValueFacts::Kind;
      if (joined.is(Kind::Number)) {
        if (joined.range)
          return IntegerType::get(ctx, 32);
        return Float64Type::get(ctx);
      }
      if (joined.is(Kind::Boolean))
        return IntegerType::get(ctx, 1);
      if (joined.is(Kind::String))
        return LLVM::LLVMPointerType::get(ctx);
      return {};
    };

    llvm::DenseMap<const BindingSlots::Slot *, Type> cellTypes;
    module.walk([&](Operation *op) {
      Value ref = llvm::TypeSwitch<Operation *, Value>(op)
                      .Case<dyn::CellOp, dyn::LoadOp, dyn::StoreOp>(
                          [](auto access) { return access.getRef(); })
                      .Default([](Operation *) { return Value{}; });
      if (!ref)
        return;
      const auto *slot = slots.storage(ref);
      if (!slot || slot->owner != BindingSlots::Slot::Owner::Cell ||
          slot->opaque || !facts.get(slot->initial).isOrdinary())
        return;
      auto [it, inserted] = cellTypes.try_emplace(slot);
      if (inserted)
        it->second = select(slot->initial, slot->writes);
      if (it->second)
        types.try_emplace(op, it->second);
    });

    llvm::DenseMap<Operation *, SmallVector<Attribute>> layouts;
    for (const auto &field : slots.getFields().all()) {
      if (field.inputs.empty() || field.cell ||
          !llvm::all_of(field.reads, [](Operation *read) {
            return isa<dyn::ValueType>(read->getResult(0).getType());
          }))
        continue;
      auto writes = llvm::map_range(
          field.inputs, [](OpOperand *input) { return input->get(); });
      Value initial = field.inputs.front()->get();
      if (!facts.get(initial).isOrdinary())
        continue;
      if (Type type = select(initial, writes)) {
        for (OpOperand *input : field.inputs)
          captures.try_emplace(input, type);
        for (Operation *read : field.reads)
          types.try_emplace(read, type);
        if (field.frame) {
          auto [layout, inserted] = layouts.try_emplace(field.frame);
          if (inserted)
            llvm::append_range(layout->second,
                               field.frame->getAttrOfType<ArrayAttr>("layout"));
          layout->second[field.index] = TypeAttr::get(type);
        }
      }
    }
    Builder builder(ctx);
    for (auto &[owner, layout] : layouts)
      owner->setAttr("layout", builder.getArrayAttr(layout));
  }

  Type get(Operation *op) const { return types.lookup(op); }
  Type get(OpOperand &operand) const { return captures.lookup(&operand); }

private:
  llvm::DenseMap<Operation *, Type> types;
  llvm::DenseMap<OpOperand *, Type> captures;
};
