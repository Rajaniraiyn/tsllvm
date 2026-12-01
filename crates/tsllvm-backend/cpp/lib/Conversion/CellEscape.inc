struct CellUses {
  bool forwarded = false;
  bool writes = false;
};

// A direct call can borrow a cell when every transitive use of its formal
// is a slot access or another private direct call. Unknown uses can publish
// the address, including closure captures and suspension frame saves.
static std::optional<CellUses> analyzeCellUses(Value ref,
                                               SymbolTableCollection &symbols) {
  SmallVector<Value> pending{ref};
  llvm::DenseSet<Value> visited;
  CellUses result;
  while (!pending.empty()) {
    Value current = pending.pop_back_val();
    if (!visited.insert(current).second)
      continue;
    for (OpOperand &use : current.getUses()) {
      Operation *user = use.getOwner();
      if (isa<dyn::StoreOp>(user)) {
        result.writes = true;
        continue;
      }
      if (isa<dyn::LoadOp>(user))
        continue;
      auto call = dyn_cast<func::CallOp>(user);
      if (!call)
        return std::nullopt;
      auto callee = symbols.lookupNearestSymbolFrom<func::FuncOp>(
          call, call.getCalleeAttr());
      if (!callee || callee.isExternal() || !callee.isPrivate())
        return std::nullopt;
      pending.push_back(callee.getArgument(use.getOperandNumber()));
      result.forwarded = true;
    }
  }
  return result;
}

static void applyCellEscapeFacts(ModuleOp module,
                                 llvm::DenseSet<Value> &privateSlots) {
  SymbolTableCollection symbols;
  UnitAttr proved = UnitAttr::get(module.getContext());
  module.walk([&](func::FuncOp fn) {
    if (!fn.isPrivate() || fn.isExternal())
      return;
    for (BlockArgument arg : fn.getArguments()) {
      if (!isa<dyn::RefType>(arg.getType()))
        continue;
      if (auto uses = analyzeCellUses(arg, symbols)) {
        fn.setArgAttr(arg.getArgNumber(),
                      LLVM::LLVMDialect::getNoCaptureAttrName(), proved);
        if (!uses->writes)
          fn.setArgAttr(arg.getArgNumber(),
                        LLVM::LLVMDialect::getReadonlyAttrName(), proved);
      }
    }
  });

  SmallVector<dyn::CellOp> cells;
  module.walk([&](dyn::CellOp cell) {
    if (!cell->getParentOfType<func::FuncOp>())
      return;
    auto uses = analyzeCellUses(cell.getRef(), symbols);
    if (uses && uses->forwarded)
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
