struct NativeStringABI {
  uint64_t extent;
  uint64_t alignment;
  unsigned addressBits;
};

static std::optional<NativeStringABI> nativeStringABI(ModuleOp module) {
  auto attr = module->getAttrOfType<StringAttr>(
      LLVM::LLVMDialect::getDataLayoutAttrName());
  if (!attr)
    return std::nullopt;
  auto layout = llvm::DataLayout::parse(attr.getValue());
  if (!layout) {
    llvm::consumeError(layout.takeError());
    return std::nullopt;
  }

  // The decoded String is a live tsstr. The sum of field sizes is a
  // lower bound on the extent on any target because padding only adds bytes.
  constexpr uint64_t fixedBytes =
      sizeof(tsheapheader::rc) + sizeof(tsheapheader::shape_id) +
      sizeof(tsheapheader::kind) + sizeof(tsstr::len);
  return NativeStringABI{fixedBytes + 2 * layout->getPointerSize(),
                         layout->getPointerABIAlignment(0).value(),
                         layout->getIndexSizeInBits(0)};
}

static SmallVector<NamedAttribute, 4>
nativeCallAttributes(OpBuilder &builder, Type type, const ValueFacts &proof,
                     std::optional<NativeStringABI> strings) {
  SmallVector<NamedAttribute, 4> attrs{
      builder.getNamedAttr("llvm.noundef", builder.getUnitAttr())};
  if (!type)
    return attrs;
  if (isa<LLVM::LLVMPointerType>(type)) {
    attrs.push_back(
        builder.getNamedAttr("llvm.nonnull", builder.getUnitAttr()));
    if (strings) {
      attrs.push_back(builder.getNamedAttr(
          "llvm.dereferenceable", builder.getI64IntegerAttr(strings->extent)));
      attrs.push_back(builder.getNamedAttr(
          "llvm.align", builder.getI64IntegerAttr(strings->alignment)));
    }
  }
  if (type.isInteger(1) && proof.constantBoolean) {
    bool value = *proof.constantBoolean;
    attrs.push_back(builder.getNamedAttr(
        "llvm.range",
        LLVM::ConstantRangeAttr::get(builder.getContext(), 1, value, !value)));
  }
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
                              const LoweringFacts &facts, bool contracts,
                              std::optional<NativeStringABI> strings) {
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
      if (contracts && joined.isOrdinary())
        for (NamedAttribute attr :
             nativeCallAttributes(builder, type, joined, strings))
          fn.setArgAttr(index, attr.getName(), attr.getValue());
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
static bool specializeNativeCallResults(
    MLIRContext *ctx, const PrivateCallers &callers, const LoweringFacts &facts,
    SmallVectorImpl<dyn::UnboxScalarOp> &unboxes, bool contracts,
    std::optional<NativeStringABI> strings) {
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
    if (contracts && joined.isOrdinary())
      for (NamedAttribute attr :
           nativeCallAttributes(builder, type, joined, strings))
        fn.setResultAttr(0, attr.getName(), attr.getValue());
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
