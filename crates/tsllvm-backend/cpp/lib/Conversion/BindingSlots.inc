// A store is performed at most once per allocation if its block cannot
// run again without passing through the block which creates the cell.
static bool cellWriteRepeats(dyn::CellOp cell, dyn::StoreOp store) {
  Block *reset = cell->getBlock(), *write = store->getBlock();
  if (write == reset)
    return false;
  SmallVector<Block *> work(write->getSuccessors());
  llvm::SmallPtrSet<Block *, 8> visited;
  while (!work.empty()) {
    Block *block = work.pop_back_val();
    if (block == reset || !visited.insert(block).second)
      continue;
    if (block == write)
      return true;
    llvm::append_range(work, block->getSuccessors());
  }
  return false;
}

// A slot has one identity even when its address is taken at several sites.
// Keep the list of all possible writes for type facts, and retain a more
// precise reaching definition within each block where memory effects permit.
// Record the write operands so pure reboxing can replace their values without
// invalidating the alias and reaching-write proofs.
class BindingSlots {
public:
  struct Slot {
    enum class Owner { Local, Cell, Global, Field };
    Owner owner;
    OpOperand *initial = nullptr;
    bool startsInTDZ = false;
    bool opaque = false;
    bool published = false;
    SmallVector<OpOperand *, 2> writes;
    Slot *storage = nullptr;

    Value initialValue() const { return initial ? initial->get() : Value{}; }
    auto storedValues() const {
      return llvm::map_range(writes,
                             [](OpOperand *write) { return write->get(); });
    }
  };

  explicit BindingSlots(ModuleOp module) : fields(module) {
    SymbolTableCollection symbols;
    module.walk([&](Operation *op) {
      if (auto global = dyn_cast<dyn::GlobalOp>(op))
        slots.try_emplace(op,
                          Slot{Slot::Owner::Global, {}, global.getLexical()});
      if (auto local = dyn_cast<dyn::LocalOp>(op))
        slots.try_emplace(op, Slot{Slot::Owner::Local});
      if (auto cell = dyn_cast<dyn::CellOp>(op))
        slots.try_emplace(op,
                          Slot{Slot::Owner::Cell, &cell.getInitialMutable()});
      if (isa<dyn::CaptureOp, dyn::FrameRestoreOp>(op) &&
          isa<dyn::RefType>(op->getResult(0).getType()))
        slots.try_emplace(op, Slot{Slot::Owner::Field, {}, false, true});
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
      if (Value cell = fields.origin(address); cell && cell != address) {
        slot->storage = addresses.lookup(cell);
        slot->storage->published = true;
      }
    }
    for (auto [address, slot] : addresses) {
      Slot *storage = slot->storage ? slot->storage : slot;
      for (OpOperand &use : address.getUses()) {
        Operation *user = use.getOwner();
        if (isa<dyn::LoadOp>(user))
          continue;
        if (auto store = dyn_cast<dyn::StoreOp>(user))
          storage->writes.push_back(&store.getValueMutable());
        else if (auto *field = fields.lookup(use); field && field->cell)
          storage->published = true;
        else
          storage->opaque = true;
      }
    }

    module.walk([&](Block *block) {
      llvm::SmallDenseMap<const Slot *, OpOperand *, 4> locals, exposed;
      auto latest = [&](const Slot *slot) -> auto & {
        const auto *storage = slot->storage ? slot->storage : slot;
        return storage->opaque || storage->published ||
                       storage->owner == Slot::Owner::Global
                   ? exposed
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
            latest(slot)[slot] = &store.getValueMutable();
          continue;
        }
        if (auto cell = dyn_cast<dyn::CellOp>(op)) {
          auto *slot = lookup(cell.getRef());
          latest(slot)[slot] = &cell.getInitialMutable();
          continue;
        }
        // A synchronous callback can write global and escaped storage.
        if (!isMemoryEffectFree(&op))
          exposed.clear();
      }
    });
  }

  const Slot *lookup(Value ref) const { return addresses.lookup(ref); }
  const Slot *storage(Value ref) const {
    const auto *slot = lookup(ref);
    return slot && slot->storage ? slot->storage : slot;
  }
  Value reachingValue(dyn::LoadOp load) const {
    auto *write = reaching.lookup(load);
    return write ? write->get() : Value{};
  }
  const BindingFields &getFields() const { return fields; }

private:
  BindingFields fields;
  llvm::DenseMap<Operation *, Slot> slots;
  llvm::DenseMap<Value, Slot *> addresses;
  llvm::DenseMap<Operation *, OpOperand *> reaching;
};
