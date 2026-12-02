constexpr StringLiteral ClosedFunctionAttr =
    dyn::DynDialect::ClosedAttrHelper::getNameStr();
using PrivateCallers = llvm::MapVector<Operation *, SmallVector<func::CallOp>>;

static PrivateCallers collectPrivateCallers(ModuleOp module,
                                            bool includeClosed = false) {
  PrivateCallers callers;
  auto uses = SymbolTable::getSymbolUses(&module->getRegion(0));
  if (!uses)
    return callers;

  SymbolTable symbols(module);
  llvm::DenseSet<Operation *> seenCalls;
  llvm::DenseSet<Operation *> escapes;
  for (const auto &use : *uses) {
    SymbolRefAttr ref = use.getSymbolRef();
    auto fn = symbols.lookup<func::FuncOp>(ref.getRootReference());
    if (!fn || fn.isExternal() ||
        !(fn.isPrivate() || (includeClosed && fn->hasAttr(ClosedFunctionAttr))))
      continue;
    auto call = dyn_cast<func::CallOp>(use.getUser());
    if (call && call.getCalleeAttr() == ref) {
      if (seenCalls.insert(call).second)
        callers[fn].push_back(call);
    } else {
      escapes.insert(fn);
    }
  }

  for (Operation *operation : escapes)
    callers.erase(operation);
  return callers;
}

// Close direct formals and argument-vector reads over their complete set of
// callers. A null operand denotes a missing argument.
class ClosedCallInputs {
public:
  ClosedCallInputs(ModuleOp module, const PrivateCallers &callers) {
    for (const auto &[op, calls] : callers) {
      auto fn = cast<func::FuncOp>(op);
      for (BlockArgument arg : fn.getArguments()) {
        if (!isa<dyn::ValueType>(arg.getType()))
          continue;
        auto &sources = inputs[arg];
        for (func::CallOp call : calls)
          sources.push_back(&call->getOpOperand(arg.getArgNumber()));
      }
    }

    auto uses = SymbolTable::getSymbolUses(&module->getRegion(0));
    if (!uses)
      return;

    SymbolTable symbols(module);
    llvm::MapVector<Operation *, SmallVector<dyn::ClosureOp>> allocations;
    llvm::DenseSet<Operation *> opaqueEntries;
    for (const auto &use : *uses) {
      SymbolRefAttr ref = use.getSymbolRef();
      auto entry = symbols.lookup<func::FuncOp>(ref.getRootReference());
      if (!entry || entry.isExternal() ||
          !(entry.isPrivate() || entry->hasAttr(ClosedFunctionAttr)))
        continue;
      if (auto closure = dyn_cast<dyn::ClosureOp>(use.getUser());
          closure && closure.getEntryAttr() == ref) {
        allocations[entry].push_back(closure);
      } else if (auto capture = dyn_cast<dyn::CaptureOp>(use.getUser());
                 !capture || capture.getEnvironmentAttr() != ref) {
        opaqueEntries.insert(entry);
      }
    }

    for (const auto &[op, closures] : allocations) {
      auto entry = cast<func::FuncOp>(op);
      if (opaqueEntries.contains(entry) ||
          !onlyReadsEnvironment(entry.getArgument(0), symbols, callers))
        continue;
      auto invokes = collectInvokes(closures, callers);
      if (!invokes || invokes->empty())
        continue;
      entry.walk([&](dyn::ArgOp arg) {
        if (arg.getArgs() != entry.getArgument(2) ||
            arg.getCount() != entry.getArgument(3))
          return;
        auto &sources = inputs[arg.getResult()];
        for (dyn::InvokeOp invoke : *invokes)
          sources.push_back(arg.getIndex() < invoke.getArgs().size()
                                ? &invoke.getArgsMutable()[arg.getIndex()]
                                : nullptr);
      });
    }
  }

  ArrayRef<OpOperand *> lookup(Value value) const {
    auto it = inputs.find(value);
    if (it == inputs.end())
      return {};
    return it->second;
  }

private:
  // Code can also publish the callable through its implicit self argument,
  // for instance via arguments.callee. Permit only environment reads.
  static bool onlyReadsEnvironment(BlockArgument self, SymbolTable &symbols,
                                   const PrivateCallers &callers) {
    SmallVector<BlockArgument> pending{self};
    llvm::DenseSet<Value> visited;
    while (!pending.empty()) {
      BlockArgument arg = pending.pop_back_val();
      if (!visited.insert(arg).second)
        continue;
      for (OpOperand &use : arg.getUses()) {
        if (isa<dyn::CaptureOp>(use.getOwner()))
          continue;
        auto call = dyn_cast<func::CallOp>(use.getOwner());
        if (!call)
          return false;
        auto body = symbols.lookup<func::FuncOp>(call.getCallee());
        if (!body || !callers.count(body))
          return false;
        pending.push_back(body.getArgument(use.getOperandNumber()));
      }
    }
    return true;
  }

  // Follow the single-block factory return also recognized for known-entry
  // dispatch. All callers of the factory must be in the module.
  static std::optional<SmallVector<dyn::InvokeOp>>
  collectInvokes(ArrayRef<dyn::ClosureOp> closures,
                 const PrivateCallers &callers) {
    SmallVector<Value> pending;
    for (dyn::ClosureOp closure : closures)
      pending.push_back(closure.getResult());
    llvm::DenseSet<Value> visited;
    SmallVector<dyn::InvokeOp> invokes;
    while (!pending.empty()) {
      Value value = pending.pop_back_val();
      if (!visited.insert(value).second)
        continue;
      for (OpOperand &use : value.getUses()) {
        Operation *op = use.getOwner();
        if (auto invoke = dyn_cast<dyn::InvokeOp>(op);
            invoke && use.getOperandNumber() == 0) {
          invokes.push_back(invoke);
        } else if (auto check = dyn_cast<dyn::CheckInitOp>(op)) {
          pending.push_back(check.getResult());
        } else if (auto ret = dyn_cast<func::ReturnOp>(op)) {
          auto factory = cast<func::FuncOp>(ret->getParentOp());
          auto it = callers.find(factory);
          if (it == callers.end() || ret.getNumOperands() != 1 ||
              !llvm::hasSingleElement(factory.getBody()))
            return std::nullopt;
          for (func::CallOp call : it->second)
            pending.push_back(call.getResult(0));
        } else if (!isa<dyn::IsExceptionOp>(op)) {
          return std::nullopt;
        }
      }
    }
    return invokes;
  }

  llvm::DenseMap<Value, SmallVector<OpOperand *, 2>> inputs;
};
