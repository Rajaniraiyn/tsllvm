// Check the same pointer contracts the normal lowering hands to LLVM. Remove
// all four attributes first so the optimizer cannot assume the checks pass.
static Value nativeStringPointerValid(OpBuilder &builder, Location loc,
                                      Value pointer, IntegerAttr alignment,
                                      IntegerType addressType) {
  Value null = LLVM::ZeroOp::create(builder, loc, pointer.getType());
  Value nonnull = LLVM::ICmpOp::create(builder, loc, LLVM::ICmpPredicate::ne,
                                       pointer, null);
  if (!alignment || alignment.getInt() == 1)
    return nonnull;

  Value bits = LLVM::PtrToAddrOp::create(builder, loc, addressType, pointer);
  Value mask = LLVM::ConstantOp::create(
      builder, loc, addressType,
      builder.getIntegerAttr(addressType, alignment.getInt() - 1));
  Value low = LLVM::AndOp::create(builder, loc, bits, mask);
  Value zero = LLVM::ZeroOp::create(builder, loc, addressType);
  Value aligned =
      LLVM::ICmpOp::create(builder, loc, LLVM::ICmpPredicate::eq, low, zero);
  return LLVM::AndOp::create(builder, loc, nonnull, aligned);
}

static void checkNativeStringContracts(ModuleOp module) {
  IRRewriter rw(module.getContext());
  auto stringABI = nativeStringABI(module);
  auto addressType = rw.getIntegerType(stringABI ? stringABI->addressBits : 64);
  constexpr StringRef pointerAttrs[] = {"llvm.nonnull", "llvm.align",
                                        "llvm.dereferenceable", "llvm.noundef"};
  for (auto fn : module.getOps<LLVM::LLVMFuncOp>()) {
    if (fn.isExternal())
      continue;
    Location loc = fn.getLoc();
    Block *trap = nullptr;
    auto guard = [&](Value valid) {
      Block *before = rw.getInsertionBlock();
      Block *next = rw.splitBlock(before, rw.getInsertionPoint());
      if (!trap) {
        trap = rw.createBlock(&fn.getBody());
        LLVM::CallIntrinsicOp::create(rw, loc, rw.getStringAttr("llvm.trap"),
                                      ValueRange{});
        LLVM::UnreachableOp::create(rw, loc);
      }
      rw.setInsertionPointToEnd(before);
      LLVM::CondBrOp::create(rw, loc, valid, next, ValueRange{}, trap,
                             ValueRange{});
    };

    rw.setInsertionPointToStart(&fn.getBody().front());
    Value argumentsValid;
    for (auto [index, arg] :
         llvm::enumerate(fn.getBody().front().getArguments())) {
      if (!fn.getArgAttr(index, "llvm.nonnull"))
        continue;
      auto alignment = fn.getArgAttrOfType<IntegerAttr>(index, "llvm.align");
      for (StringRef attr : pointerAttrs)
        fn.removeArgAttr(index, attr);
      Value valid =
          nativeStringPointerValid(rw, loc, arg, alignment, addressType);
      argumentsValid =
          argumentsValid
              ? LLVM::AndOp::create(rw, loc, argumentsValid, valid).getResult()
              : valid;
    }
    if (argumentsValid)
      guard(argumentsValid);

    if (fn.getResultTypes().empty() || !fn.getResultAttr(0, "llvm.nonnull"))
      continue;
    auto alignment = fn.getResultAttrOfType<IntegerAttr>(0, "llvm.align");
    for (StringRef attr : pointerAttrs)
      fn.removeResultAttr(0, attr);
    SmallVector<LLVM::ReturnOp> returns;
    fn.walk([&](LLVM::ReturnOp ret) { returns.push_back(ret); });
    for (auto ret : returns) {
      rw.setInsertionPoint(ret);
      guard(nativeStringPointerValid(rw, ret.getLoc(), ret.getArg(), alignment,
                                     addressType));
    }
  }
}
