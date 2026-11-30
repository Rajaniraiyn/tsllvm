// Pair each environment field with every creator and reader. A field can
// name one static cell allocation site across arbitrarily many activations.
class ClosureFields {
public:
  struct Field {
    SmallVector<OpOperand *, 2> inputs;
    SmallVector<dyn::CaptureOp, 2> reads;
    Value cell;
  };

  explicit ClosureFields(ModuleOp module) {
    bool complete = true;
    module.walk([&](Operation *op) {
      if (auto closure = dyn_cast<dyn::ClosureOp>(op)) {
        for (OpOperand &input : closure->getOpOperands())
          fields[{closure.getEntryAttr(), input.getOperandNumber()}]
              .inputs.push_back(&input);
      } else if (auto read = dyn_cast<dyn::CaptureOp>(op)) {
        auto environment = read.getEnvironmentAttr();
        if (!environment)
          if (auto closure = read.getFunction().getDefiningOp<dyn::ClosureOp>())
            environment = closure.getEntryAttr();
        if (!environment) {
          complete = false;
          return;
        }
        fields[{environment, read.getIndex()}].reads.push_back(read);
      }
    });
    if (!complete) {
      fields.clear();
      return;
    }

    bool changed;
    do {
      changed = false;
      for (auto &[key, field] : fields) {
        if (field.cell || field.inputs.empty() ||
            !llvm::all_of(field.reads, [](dyn::CaptureOp read) {
              return isa<dyn::RefType>(read.getResult().getType());
            }))
          continue;
        Value cell = origin(field.inputs.front()->get());
        if (!cell || !llvm::all_of(field.inputs, [&](OpOperand *input) {
              return origin(input->get()) == cell;
            }))
          continue;
        changed = true;
        field.cell = cell;
        for (dyn::CaptureOp read : field.reads)
          origins.try_emplace(read.getResult(), cell);
      }
    } while (changed);

    for (auto &[key, field] : fields) {
      for (OpOperand *input : field.inputs)
        uses.try_emplace(input, &field);
      for (auto read : field.reads)
        reads.try_emplace(read, &field);
    }
  }

  Value origin(Value ref) const {
    return ref.getDefiningOp<dyn::CellOp>() ? ref : origins.lookup(ref);
  }

  const Field *lookup(OpOperand &input) const { return uses.lookup(&input); }
  const Field *lookup(dyn::CaptureOp read) const { return reads.lookup(read); }

  auto all() const {
    return llvm::map_range(fields, [](const auto &entry) -> const Field & {
      return entry.second;
    });
  }

private:
  llvm::DenseMap<std::pair<FlatSymbolRefAttr, uint64_t>, Field> fields;
  llvm::DenseMap<Value, Value> origins;
  llvm::DenseMap<OpOperand *, const Field *> uses;
  llvm::DenseMap<Operation *, const Field *> reads;
};
