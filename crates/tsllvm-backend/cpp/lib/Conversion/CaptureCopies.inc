// A copy needs both a reaching initialization and stability for the lifetime
// of the captured environment. The slot descriptor accounts for writers
// through other closures and for addresses that escaped alias analysis.
class CaptureCopies {
  using Field = ClosureFields::Field;
  struct Snapshot {
    Value value;
    Operation *definition;
  };

public:
  CaptureCopies(ModuleOp module, const BindingSlots &slots,
                const LoweringFacts &facts)
      : builder(module.getContext()), slots(slots), facts(facts),
        dominance(module) {}

  bool rewrite() {
    const auto &fields = slots.getFields();
    llvm::DenseMap<const Field *, SmallVector<Value, 2>> snapshots;
    bool changed;
    do {
      changed = false;
      for (const Field &field : fields.all()) {
        if (snapshots.contains(&field) || !field.cell)
          continue;
        auto cell = field.cell.getDefiningOp<dyn::CellOp>();
        auto snapshot = stableValue(cell);
        if (!snapshot)
          continue;
        SmallVector<Value, 2> inputs;
        for (OpOperand *input : field.inputs) {
          Value ref = input->get();
          if (ref == field.cell &&
              dominance.dominates(snapshot->definition, input->getOwner()))
            inputs.push_back(snapshot->value);
          else if (auto read = ref.getDefiningOp<dyn::CaptureOp>();
                   read && snapshots.contains(fields.lookup(read)))
            inputs.push_back(ref);
          else
            break;
        }
        if (inputs.size() != field.inputs.size())
          continue;
        snapshots.try_emplace(&field, std::move(inputs));
        changed = true;
      }
    } while (changed);

    llvm::SmallPtrSet<const Field *, 8> copies;
    for (const auto &entry : snapshots)
      copies.insert(entry.first);
    do {
      changed = false;
      for (const Field *field : llvm::make_early_inc_range(copies)) {
        if (llvm::all_of(field->reads, [&](dyn::CaptureOp read) {
              return llvm::all_of(read.getResult().getUses(),
                                  [&](OpOperand &use) {
                                    return isa<dyn::LoadOp>(use.getOwner()) ||
                                           copies.contains(fields.lookup(use));
                                  });
            }))
          continue;
        copies.erase(field);
        changed = true;
      }
    } while (changed);

    Type boxed = dyn::ValueType::get(builder.getContext());
    llvm::SmallPtrSet<Operation *, 8> cells;
    for (const Field *field : copies) {
      for (auto [input, value] :
           llvm::zip_equal(field->inputs, snapshots.find(field)->second)) {
        if (auto source = value.getDefiningOp<dyn::CaptureOp>();
            source && isa<dyn::RefType>(value.getType()) &&
            !copies.contains(fields.lookup(source))) {
          builder.setInsertionPoint(input->getOwner());
          value = dyn::LoadOp::create(builder, input->getOwner()->getLoc(),
                                      boxed, value);
        }
        input->set(value);
      }
      cells.insert(field->cell.getDefiningOp());
    }

    for (const Field *field : copies) {
      for (dyn::CaptureOp read : field->reads) {
        Value value = read.getResult();
        value.setType(boxed);
        for (OpOperand &use : llvm::make_early_inc_range(value.getUses())) {
          if (auto load = dyn_cast<dyn::LoadOp>(use.getOwner())) {
            load.getResult().replaceAllUsesWith(value);
            load.erase();
          }
        }
      }
    }

    for (Operation *op : cells) {
      auto cell = cast<dyn::CellOp>(op);
      auto uses = cell.getRef().getUses();
      if (!llvm::all_of(uses, [](OpOperand &use) {
            return isa<dyn::StoreOp>(use.getOwner());
          }))
        continue;
      for (OpOperand &use : llvm::make_early_inc_range(uses))
        use.getOwner()->erase();
      cell.erase();
    }
    return !copies.empty();
  }

private:
  // A store is performed at most once per allocation if its block cannot
  // run again without passing through the block which creates the cell.
  static bool writeRepeats(dyn::CellOp cell, dyn::StoreOp store) {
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

  std::optional<Snapshot> stableValue(dyn::CellOp cell) {
    const auto *slot = slots.storage(cell.getRef());
    if (slot->opaque || slot->writes.size() > 1)
      return {};
    Value value = cell.getInitial();
    Operation *definition = cell;
    if (!slot->writes.empty()) {
      auto uses = cell.getRef().getUsers();
      auto direct = llvm::find_if(
          uses, [](Operation *op) { return isa<dyn::StoreOp>(op); });
      if (direct == uses.end())
        return {}; // A write through another closure can occur later.
      auto store = cast<dyn::StoreOp>(*direct);
      if (writeRepeats(cell, store))
        return {};
      value = store.getValue();
      // The RHS may dominate creation even when its store does not.
      definition = store;
    }
    if (facts.get(value).isOrdinary())
      return Snapshot{value, definition};
    return std::nullopt;
  }

  OpBuilder builder;
  const BindingSlots &slots;
  const LoweringFacts &facts;
  DominanceInfo dominance;
};
