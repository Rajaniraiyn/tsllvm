// A slot has one identity even when its address is taken at several sites.
// Keep the list of all possible writes for type facts, and retain a more
// precise reaching definition within each block where memory effects permit.
class BindingSlots {
public:
  struct Slot {
    enum class Owner { Local, Cell, Global, Capture };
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
      if (auto capture = dyn_cast<dyn::CaptureOp>(op);
          capture && isa<dyn::RefType>(capture.getResult().getType()))
        slots.try_emplace(op, Slot{Slot::Owner::Capture, {}, false, true});
    });
    module.walk([&](Operation *op) {
      if (auto it = slots.find(op); it != slots.end() && op->getNumResults())
        addresses.try_emplace(op->getResult(0), &it->second);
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
      llvm::SmallDenseMap<const Slot *, Value, 4> locals, exposed;
      auto latest = [&](const Slot *slot) -> auto & {
        return slot->opaque || slot->owner == Slot::Owner::Global ? exposed
                                                                  : locals;
      };
      for (Operation &op : *block) {
        if (auto load = dyn_cast<dyn::LoadOp>(op)) {
          if (auto *slot = lookup(load.getRef()))
            if (auto value = latest(slot).lookup(slot))
              reaching.try_emplace(load, value);
          continue;
        }
        if (auto store = dyn_cast<dyn::StoreOp>(op)) {
          auto *slot = lookup(store.getRef());
          // An untracked reference or capture may denote any exposed slot.
          // A direct store into an exposed slot can likewise change what a
          // previously loaded capture points at.
          if (!slot || &latest(slot) == &exposed)
            exposed.clear();
          if (slot)
            latest(slot)[slot] = store.getValue();
          continue;
        }
        if (auto cell = dyn_cast<dyn::CellOp>(op)) {
          auto *slot = lookup(cell.getRef());
          latest(slot)[slot] = cell.getInitial();
          continue;
        }
        // A synchronous callback can write global and escaped storage.
        if (!isMemoryEffectFree(&op))
          exposed.clear();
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
