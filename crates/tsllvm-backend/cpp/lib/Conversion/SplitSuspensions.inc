/// Separate eager parameter initialization from the stackless generator body.
/// Cutting each suspend edge creates additional CFG entry points. An SSA use
/// that loses its dominating definition crosses one of those entries.
static LogicalResult splitGenerator(dyn::GeneratorStartOp start) {
  auto factory = start->getParentOfType<func::FuncOp>();
  if (!factory)
    return start.emitOpError("expected an enclosing generator function");
  Location loc = start.getLoc();
  OpBuilder builder(factory);
  auto *context = factory.getContext();
  Type valueType = dyn::ValueType::get(context);
  Type refType = dyn::RefType::get(context);
  Type controlType = builder.getI64Type();
  auto resumeType = builder.getFunctionType(
      {refType, controlType, controlType, valueType}, {valueType});
  std::string resumeName = (factory.getSymName() + ".resume").str();
  auto resume = func::FuncOp::create(builder, loc, resumeName, resumeType);
  resume.setPrivate();

  Block *entry = resume.addEntryBlock();
  Value frame = entry->getArgument(0);
  Value state = entry->getArgument(1);
  Value kind = entry->getArgument(2);
  Value input = entry->getArgument(3);
  Block *body = start.getBody();
  if (body->getParent() != &factory.getBody() || body->getNumArguments())
    return start.emitOpError(
        "expected a generator body without block arguments");

  resume.getBody().getBlocks().splice(
      resume.getBody().end(), factory.getBody().getBlocks(),
      body->getIterator(), factory.getBody().end());

  SmallVector<dyn::SuspendOp> suspensions;
  resume.walk([&](dyn::SuspendOp suspend) { suspensions.push_back(suspend); });
  SmallVector<Block *> continuations{body};
  for (auto suspend : suspensions) {
    Block *continuation = suspend.getResume();
    if (continuation->getParent() != &resume.getBody() ||
        continuation->getNumArguments() != 2 ||
        continuation->getArgument(0).getType() != controlType ||
        continuation->getArgument(1).getType() != valueType ||
        suspend.getTransfer() > 1)
      return suspend.emitOpError(
          "expected an i64 completion kind and boxed payload");
    continuations.push_back(continuation);
  }
  builder.setInsertionPointToEnd(entry);
  for (auto [index, continuation] : llvm::enumerate(continuations)) {
    ValueRange arguments =
        index ? ValueRange(entry->getArguments().drop_front(2)) : ValueRange{};
    if (index + 1 == continuations.size()) {
      cf::BranchOp::create(builder, loc, continuation, arguments);
      break;
    }
    Value expected = arith::ConstantIntOp::create(builder, loc, index, 64);
    Value matches = arith::CmpIOp::create(
        builder, loc, arith::CmpIPredicate::eq, state, expected);
    Block *other = new Block();
    resume.getBody().getBlocks().insert(body->getIterator(), other);
    cf::CondBranchOp::create(builder, loc, matches, continuation, arguments,
                             other, ValueRange{});
    builder.setInsertionPointToEnd(other);
  }
  for (auto [index, suspend] : llvm::enumerate(suspensions)) {
    builder.setInsertionPoint(suspend);
    Value result = dyn::FrameSuspendOp::create(
        builder, suspend.getLoc(), valueType, frame, suspend.getValue(),
        builder.getI64IntegerAttr(index + 1), suspend.getTransferAttr());
    func::ReturnOp::create(builder, suspend.getLoc(), result);
    suspend.erase();
  }

  DominanceInfo dominance(resume);
  llvm::MapVector<Value, SmallVector<OpOperand *>> spills;
  resume.walk([&](Operation *op) {
    for (auto &use : op->getOpOperands()) {
      Value value = use.get();
      if (value.getParentRegion() != &resume.getBody() ||
          !dominance.dominates(value, op))
        spills[value].push_back(&use);
    }
  });

  SmallVector<Attribute> layout;
  for (const auto &[value, uses] : spills) {
    Type type = value.getType();
    auto integer = dyn_cast<IntegerType>(type);
    if (type != refType && type != valueType && !type.isF64() &&
        (!integer || integer.getWidth() > 64))
      return start.emitOpError("unsupported value live across suspension: ")
             << type;
    layout.push_back(TypeAttr::get(type));
  }

  builder.setInsertionPoint(start);
  Value generator =
      dyn::FrameCreateOp::create(builder, loc, valueType, start.getFunction(),
                                 FlatSymbolRefAttr::get(context, resumeName),
                                 builder.getArrayAttr(layout));
  Value factoryFrame =
      dyn::FrameRefOp::create(builder, loc, refType, generator);

  for (auto [index, spill] : llvm::enumerate(spills)) {
    Value value = spill.first;
    // An address that crosses a resume edge must outlive the native stack.
    if (auto local = value.getDefiningOp<dyn::LocalOp>()) {
      builder.setInsertionPoint(local);
      Value hole = dyn::HoleOp::create(builder, loc, valueType);
      Value cell = dyn::CellOp::create(builder, loc, refType, hole);
      value.replaceAllUsesWith(cell);
      local.erase();
      value = cell;
    }

    auto slot = builder.getI64IntegerAttr(index);
    if (value.getParentRegion() == &factory.getBody()) {
      builder.setInsertionPoint(start);
      dyn::FrameSaveOp::create(builder, loc, factoryFrame, value, slot);
    } else {
      if (auto *definition = value.getDefiningOp())
        builder.setInsertionPointAfter(definition);
      else
        builder.setInsertionPointToStart(cast<BlockArgument>(value).getOwner());
      dyn::FrameSaveOp::create(builder, loc, frame, value, slot);
    }

    for (auto *use : spill.second) {
      Operation *owner = use->getOwner();
      builder.setInsertionPoint(owner);
      use->set(dyn::FrameRestoreOp::create(builder, owner->getLoc(),
                                           value.getType(), frame, slot));
    }
  }

  builder.setInsertionPoint(start);
  func::ReturnOp::create(builder, loc, generator);
  start.erase();
  return success();
}

static LogicalResult splitSuspensions(ModuleOp module) {
  SmallVector<dyn::GeneratorStartOp> generators;
  module.walk(
      [&](dyn::GeneratorStartOp start) { generators.push_back(start); });
  for (auto start : generators)
    if (failed(splitGenerator(start)))
      return failure();
  WalkResult orphaned = module.walk([](dyn::SuspendOp suspend) {
    suspend.emitOpError("expected an owning generator activation");
    return WalkResult::interrupt();
  });
  return failure(orphaned.wasInterrupted());
}

struct SplitSuspensionsPass
    : tsllvm::impl::SplitSuspensionsBase<SplitSuspensionsPass> {
  void runOnOperation() override {
    if (failed(splitSuspensions(getOperation())))
      signalPassFailure();
  }
};
