// Specialize private entries whose uses are direct calls in this module.
// Each formal independently joins the representations supplied by its callers.
static SmallVector<dyn::UnboxScalarOp>
specializeNativeCalls(ModuleOp module, const LoweringFacts &facts) {
  SmallVector<dyn::UnboxScalarOp> unboxes;
  auto uses = SymbolTable::getSymbolUses(&module->getRegion(0));
  if (!uses)
    return unboxes;

  SymbolTable symbols(module);
  llvm::MapVector<Operation *, SmallVector<func::CallOp>> callers;
  llvm::DenseSet<Operation *> seenCalls;
  llvm::DenseSet<Operation *> escapes;
  for (const auto &use : *uses) {
    SymbolRefAttr ref = use.getSymbolRef();
    auto fn = symbols.lookup<func::FuncOp>(ref.getRootReference());
    if (!fn || !fn.isPrivate() || fn.isExternal())
      continue;
    auto call = dyn_cast<func::CallOp>(use.getUser());
    if (call && call.getCalleeAttr() == ref) {
      if (seenCalls.insert(call).second)
        callers[fn].push_back(call);
    } else {
      escapes.insert(fn);
    }
  }

  OpBuilder builder(module.getContext());
  for (auto &[operation, calls] : callers) {
    if (escapes.contains(operation))
      continue;
    auto fn = cast<func::FuncOp>(operation);
    SmallVector<Type> inputs(fn.getArgumentTypes());
    bool changed = false;
    for (auto [index, arg] : llvm::enumerate(fn.getArguments())) {
      if (!isa<dyn::ValueType>(arg.getType()) || arg.use_empty())
        continue;
      ValueFacts joined;
      for (auto call : calls) {
        ValueFacts proof = facts.get(call.getOperand(index));
        if (!proof.isOrdinary()) {
          joined = ValueFacts::unknown();
          break;
        }
        joined = ValueFacts::join(joined, proof);
      }
      Type type = nativeStorageType(module.getContext(), joined);
      if (!type)
        continue;

      builder.setInsertionPointToStart(&fn.front());
      Type boxedType = arg.getType();
      arg.setType(type);
      auto box = dyn::BoxScalarOp::create(builder, arg.getLoc(), boxedType, arg,
                                          UnitAttr{});
      arg.replaceAllUsesExcept(box.getResult(), box);
      for (auto call : calls) {
        builder.setInsertionPoint(call);
        auto unbox = dyn::UnboxScalarOp::create(builder, call.getLoc(), type,
                                                call.getOperand(index));
        call->setOperand(index, unbox);
        unboxes.push_back(unbox);
      }
      inputs[index] = type;
      changed = true;
    }
    if (changed)
      fn.setFunctionType(builder.getFunctionType(inputs, fn.getResultTypes()));
  }
  return unboxes;
}
