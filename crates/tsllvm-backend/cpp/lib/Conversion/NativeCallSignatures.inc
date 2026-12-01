static SmallVector<NamedAttribute, 2>
nativeCallAttributes(OpBuilder &builder, Type type, const ValueFacts &proof) {
  SmallVector<NamedAttribute, 2> attrs{
      builder.getNamedAttr("llvm.noundef", builder.getUnitAttr())};
  if (isa<LLVM::LLVMPointerType>(type))
    attrs.push_back(
        builder.getNamedAttr("llvm.nonnull", builder.getUnitAttr()));
  if (type.isInteger(32) && proof.range) {
    auto [lower, upper] = *proof.range;
    // LLVM uses half-open ranges on the native bits. Skip the full domain.
    if (lower != INT32_MIN || upper != INT32_MAX)
      attrs.push_back(builder.getNamedAttr(
          "llvm.range",
          LLVM::ConstantRangeAttr::get(builder.getContext(), 32, lower,
                                       static_cast<int64_t>(upper) + 1)));
  }
  return attrs;
}

// Each formal independently joins the representations supplied by the
// complete set of call sites.
static SmallVector<dyn::UnboxScalarOp>
specializeNativeCallArguments(MLIRContext *ctx, const PrivateCallers &callers,
                              const LoweringFacts &facts, bool contracts) {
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
      if (contracts)
        for (NamedAttribute attr : nativeCallAttributes(builder, type, joined))
          fn.setArgAttr(index, attr.getName(), attr.getValue());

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
static bool specializeNativeCallResults(
    MLIRContext *ctx, const PrivateCallers &callers, const LoweringFacts &facts,
    SmallVectorImpl<dyn::UnboxScalarOp> &unboxes, bool contracts) {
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
    if (contracts)
      for (NamedAttribute attr : nativeCallAttributes(builder, type, joined))
        fn.setResultAttr(0, attr.getName(), attr.getValue());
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
