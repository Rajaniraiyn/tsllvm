// Pair each layout field with its writes and reads. A reference field can
// name one static cell allocation site across arbitrarily many activations.
class BindingFields {
  using Key = std::pair<FlatSymbolRefAttr, uint64_t>;

public:
  struct Field {
    SmallVector<OpOperand *, 2> inputs;
    SmallVector<Operation *, 2> reads;
    Value cell;
    bool isFrame = false;
    Operation *frame = nullptr;
    unsigned index = 0;
  };

  explicit BindingFields(ModuleOp module) {
    llvm::DenseMap<FlatSymbolRefAttr, Operation *> frames;
    bool completeCaptures = true, completeFrames = true;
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
        if (environment)
          fields[{environment, read.getIndex()}].reads.push_back(read);
        else
          completeCaptures = false;
      } else if (auto save = dyn_cast<dyn::FrameSaveOp>(op)) {
        if (auto entry = save.getEntryAttr()) {
          auto &field = fields[{entry, save.getSlot()}];
          field.isFrame = true;
          field.inputs.push_back(&op->getOpOperand(1));
        } else {
          completeFrames = false;
        }
      } else if (auto restore = dyn_cast<dyn::FrameRestoreOp>(op)) {
        if (auto entry = restore.getEntryAttr()) {
          auto &field = fields[{entry, restore.getSlot()}];
          field.isFrame = true;
          field.reads.push_back(restore);
        } else {
          completeFrames = false;
        }
      } else if (isa<dyn::FrameCreateOp, dyn::AsyncFrameOp,
                     dyn::AsyncGeneratorCreateOp>(op)) {
        auto entry = op->getAttrOfType<FlatSymbolRefAttr>("entry");
        auto [it, inserted] = frames.try_emplace(entry, op);
        if (!inserted)
          it->second = nullptr;
      }
    });

    SmallVector<Key> incomplete;
    for (auto &[key, field] : fields) {
      if (field.isFrame && completeFrames) {
        field.frame = frames.lookup(key.first);
        if (field.frame &&
            key.second <
                field.frame->getAttrOfType<ArrayAttr>("layout").size()) {
          field.index = key.second;
          continue;
        }
      }
      if (field.isFrame || !completeCaptures)
        incomplete.push_back(key);
    }
    for (const auto &key : incomplete)
      fields.erase(key);

    bool changed;
    do {
      changed = false;
      for (auto &[key, field] : fields) {
        if (field.cell || field.inputs.empty() ||
            !llvm::all_of(field.reads, [](Operation *read) {
              return isa<dyn::RefType>(read->getResult(0).getType());
            }))
          continue;
        Value cell = origin(field.inputs.front()->get());
        if (!cell || !llvm::all_of(field.inputs, [&](OpOperand *input) {
              return origin(input->get()) == cell;
            }))
          continue;
        changed = true;
        field.cell = cell;
        for (Operation *read : field.reads)
          origins.try_emplace(read->getResult(0), cell);
      }
    } while (changed);

    for (auto &[key, field] : fields) {
      for (OpOperand *input : field.inputs)
        uses.try_emplace(input, &field);
      for (Operation *read : field.reads)
        reads.try_emplace(read, &field);
    }
  }

  Value origin(Value ref) const {
    return ref.getDefiningOp<dyn::CellOp>() ? ref : origins.lookup(ref);
  }

  const Field *lookup(OpOperand &input) const { return uses.lookup(&input); }
  const Field *lookup(Operation *read) const { return reads.lookup(read); }

  auto all() const {
    return llvm::map_range(fields, [](const auto &entry) -> const Field & {
      return entry.second;
    });
  }

private:
  llvm::DenseMap<Key, Field> fields;
  llvm::DenseMap<Value, Value> origins;
  llvm::DenseMap<OpOperand *, const Field *> uses;
  llvm::DenseMap<Operation *, const Field *> reads;
};
