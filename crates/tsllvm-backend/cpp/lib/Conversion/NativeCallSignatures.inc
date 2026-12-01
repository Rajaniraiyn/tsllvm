using PrivateCallers = llvm::MapVector<Operation *, SmallVector<func::CallOp>>;

static PrivateCallers collectPrivateCallers(ModuleOp module) {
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

  for (Operation *operation : escapes)
    callers.erase(operation);
  return callers;
}

// Each formal independently joins the representations supplied by the
// complete set of call sites.
static SmallVector<dyn::UnboxScalarOp>
specializeNativeCallArguments(MLIRContext *ctx, const PrivateCallers &callers,
                              const LoweringFacts &facts) {
  SmallVector<dyn::UnboxScalarOp> unboxes;
  OpBuilder builder(ctx);
  for (auto &[operation, calls] : callers) {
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
      Type type = nativeStorageType(ctx, joined);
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

// Narrow a private result only when every return has a native representation
// and the callee has no exceptional return using the boxed sentinel ABI.
static bool
specializeNativeCallResults(MLIRContext *ctx, const PrivateCallers &callers,
                            const LoweringFacts &facts,
                            SmallVectorImpl<dyn::UnboxScalarOp> &unboxes) {
  OpBuilder builder(ctx);
  bool changed = false;
  for (auto &[operation, calls] : callers) {
    auto fn = cast<func::FuncOp>(operation);
    if (fn.getResultTypes().size() != 1 ||
        !isa<dyn::ValueType>(fn.getResultTypes().front()) ||
        llvm::any_of(fn.getBody(), [](Block &block) {
          return isa<dyn::ReturnExceptionOp>(block.getTerminator());
        }))
      continue;

    ValueFacts joined;
    SmallVector<func::ReturnOp> returns;
    for (Block &block : fn.getBody()) {
      if (auto ret = dyn_cast<func::ReturnOp>(block.getTerminator())) {
        ValueFacts proof = facts.get(ret.getOperand(0));
        joined = ValueFacts::join(
            joined, proof.isOrdinary() ? proof : ValueFacts::unknown());
        returns.push_back(ret);
      }
    }
    Type type = nativeStorageType(ctx, joined);
    if (!type)
      continue;
    fn.setFunctionType(builder.getFunctionType(fn.getArgumentTypes(), {type}));
    for (func::ReturnOp ret : returns) {
      builder.setInsertionPoint(ret);
      auto unbox = dyn::UnboxScalarOp::create(builder, ret.getLoc(), type,
                                              ret.getOperand(0));
      ret->setOperand(0, unbox.getResult());
      unboxes.push_back(unbox);
    }
    for (func::CallOp call : calls) {
      Value result = call.getResult(0);
      Type boxedType = result.getType();
      result.setType(type);
      builder.setInsertionPointAfter(call);
      auto box = dyn::BoxScalarOp::create(builder, call.getLoc(), boxedType,
                                          result, UnitAttr{});
      result.replaceAllUsesExcept(box.getResult(), box);
    }
    changed = true;
  }
  return changed;
}
