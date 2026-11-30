// A slot has one identity even when its address is taken at several sites.
// Keep the list of all possible writes for type facts, and retain a more
// precise reaching definition within each block where memory effects permit.
class BindingSlots {
public:
  struct Slot {
    enum class Owner { Local, Cell, Global };
    Owner owner;
    Value initial;
    bool startsInTDZ = false;
    bool opaque = false;
    SmallVector<Value, 2> writes;
  };

  explicit BindingSlots(ModuleOp module) {
    SymbolTableCollection symbols;
    module.walk([&](Operation *op) {
      if (auto global = dyn_cast<dyn::GlobalOp>(op))
        slots.try_emplace(op,
                          Slot{Slot::Owner::Global, {}, global.getLexical()});
      if (auto local = dyn_cast<dyn::LocalOp>(op))
        slots.try_emplace(op, Slot{Slot::Owner::Local, {}});
      if (auto cell = dyn_cast<dyn::CellOp>(op))
        slots.try_emplace(op, Slot{Slot::Owner::Cell, cell.getInitial()});
    });
    module.walk([&](Operation *op) {
      if (isa<dyn::LocalOp, dyn::CellOp>(op))
        addresses.try_emplace(op->getResult(0), &slots.find(op)->second);
      if (auto ref = dyn_cast<dyn::GlobalRefOp>(op))
        if (auto global = symbols.lookupNearestSymbolFrom<dyn::GlobalOp>(
                op, ref.getNameAttr()))
          addresses.try_emplace(ref.getRef(), &slots.find(global)->second);
    });
    for (auto [address, slot] : addresses) {
      for (OpOperand &use : address.getUses()) {
        Operation *user = use.getOwner();
        if (isa<dyn::LoadOp>(user))
          continue;
        if (auto store = dyn_cast<dyn::StoreOp>(user))
          slot->writes.push_back(store.getValue());
        else
          slot->opaque = true;
      }
    }

    module.walk([&](Block *block) {
      llvm::SmallDenseMap<const Slot *, Value, 4> locals, globals;
      auto latest = [&](const Slot *slot) -> auto & {
        return slot->owner == Slot::Owner::Global ? globals : locals;
      };
      for (Operation &op : *block) {
        if (auto load = dyn_cast<dyn::LoadOp>(op)) {
          if (auto *slot = lookup(load.getRef()); slot && !slot->opaque)
            if (auto value = latest(slot).lookup(slot))
              reaching.try_emplace(load, value);
          continue;
        }
        if (auto store = dyn_cast<dyn::StoreOp>(op)) {
          if (auto *slot = lookup(store.getRef()))
            latest(slot)[slot] = store.getValue();
          continue;
        }
        if (auto cell = dyn_cast<dyn::CellOp>(op)) {
          locals[lookup(cell.getRef())] = cell.getInitial();
          continue;
        }
        // Even without a first-class address, a global can be reassigned by
        // a synchronous callback. Private activation storage cannot.
        if (!isMemoryEffectFree(&op))
          globals.clear();
      }
    });
  }

  const Slot *lookup(Value ref) const { return addresses.lookup(ref); }
  Value reachingValue(dyn::LoadOp load) const { return reaching.lookup(load); }

private:
  llvm::DenseMap<Operation *, Slot> slots;
  llvm::DenseMap<Value, Slot *> addresses;
  llvm::DenseMap<Operation *, Value> reaching;
};
