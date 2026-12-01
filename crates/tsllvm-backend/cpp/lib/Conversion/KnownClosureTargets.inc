static Value stripInitializedAlias(Value value) {
  while (auto check = value.getDefiningOp<dyn::CheckInitOp>())
    value = check.getValue();
  return value;
}

// Ordinary closure allocations fix the native entry for that object.
// Propagate this fact through simple factory returns as well as direct uses.
static FlatSymbolRefAttr knownClosureEntry(Value callee, SymbolTable &symbols) {
  Value source = stripInitializedAlias(callee);
  if (auto call = source.getDefiningOp<func::CallOp>()) {
    auto factory = symbols.lookupNearestSymbolFrom<func::FuncOp>(
        call, call.getCalleeAttr());
    if (!factory || !llvm::hasSingleElement(factory.getBody()))
      return {};
    auto ret = dyn_cast<func::ReturnOp>(factory.front().getTerminator());
    if (!ret || ret.getNumOperands() != 1)
      return {};
    source = stripInitializedAlias(ret.getOperand(0));
  }
  if (auto closure = source.getDefiningOp<dyn::ClosureOp>())
    return closure.getEntryAttr();
  return {};
}
