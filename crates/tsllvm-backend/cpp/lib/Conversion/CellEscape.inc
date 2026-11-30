// A direct call can borrow a cell when every transitive use of its formal
// is a slot access or another private direct call. Unknown uses can publish
// the address, including closure captures and suspension frame saves.
static bool borrowsCell(Value ref, SymbolTableCollection &symbols) {
  SmallVector<Value> pending{ref};
  llvm::DenseSet<Value> visited;
  bool borrowed = false;
  while (!pending.empty()) {
    Value current = pending.pop_back_val();
    if (!visited.insert(current).second)
      continue;
    for (OpOperand &use : current.getUses()) {
      Operation *user = use.getOwner();
      if (isa<dyn::LoadOp, dyn::StoreOp>(user))
        continue;
      auto call = dyn_cast<func::CallOp>(user);
      if (!call)
        return false;
      auto callee = symbols.lookupNearestSymbolFrom<func::FuncOp>(
          call, call.getCalleeAttr());
      if (!callee || callee.isExternal() || !callee.isPrivate())
        return false;
      pending.push_back(callee.getArgument(use.getOperandNumber()));
      borrowed = true;
    }
  }
  return borrowed;
}

static void stackAllocateBorrowedCells(ModuleOp module,
                                       llvm::DenseSet<Value> &privateSlots) {
  SymbolTableCollection symbols;
  SmallVector<dyn::CellOp> cells;
  module.walk([&](dyn::CellOp cell) {
    if (cell->getParentOfType<func::FuncOp>() &&
        borrowsCell(cell.getRef(), symbols))
      cells.push_back(cell);
  });

  for (auto cell : cells) {
    auto caller = cell->getParentOfType<func::FuncOp>();
    OpBuilder builder = OpBuilder::atBlockBegin(&caller.front());
    auto local =
        dyn::LocalOp::create(builder, cell.getLoc(), cell.getRef().getType());
    privateSlots.insert(local.getRef());
    // Each execution of the original allocation still initializes the slot.
    // Reusing an activation slot across loop iterations keeps stack use
    // bounded.
    builder.setInsertionPoint(cell);
    dyn::StoreOp::create(builder, cell.getLoc(), cell.getInitial(),
                         local.getRef(), dyn::HintAttr{});
    cell.getRef().replaceAllUsesWith(local.getRef());
    cell.erase();
  }
}
