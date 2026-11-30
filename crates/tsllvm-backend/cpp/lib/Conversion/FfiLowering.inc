// The descriptor supplies native types at compilation time. Only argument
// checks and the loader handle remain dynamic in the generated wrapper.

static Type ffiNativeType(char type, Runtime &rt, OpBuilder &builder) {
  switch (type) {
  case 'v':
    return rt.voidTy();
  case 'i':
  case 'I':
    return rt.i32();
  case 'l':
  case 'L':
    return rt.i64();
  case 'f':
    return builder.getF32Type();
  case 'd':
    return builder.getF64Type();
  case 'p':
    return rt.ptr();
  default:
    return {};
  }
}

static Value ffiFromBits(OpBuilder &builder, Location loc, Value bits,
                         char code, Runtime &rt) {
  switch (code) {
  case 'i':
  case 'I':
    return LLVM::TruncOp::create(builder, loc, rt.i32(), bits);
  case 'f': {
    Value raw = LLVM::TruncOp::create(builder, loc, rt.i32(), bits);
    return LLVM::BitcastOp::create(builder, loc, builder.getF32Type(), raw);
  }
  case 'd':
    return LLVM::BitcastOp::create(builder, loc, builder.getF64Type(), bits);
  case 'p':
    return LLVM::IntToPtrOp::create(builder, loc, rt.ptr(), bits);
  default:
    return bits;
  }
}

static Value ffiToBits(OpBuilder &builder, Location loc, Value value, char code,
                       Runtime &rt) {
  switch (code) {
  case 'f':
    value = LLVM::BitcastOp::create(builder, loc, rt.i32(), value);
    [[fallthrough]];
  case 'i':
  case 'I':
    return LLVM::ZExtOp::create(builder, loc, rt.i64(), value);
  case 'd':
    return LLVM::BitcastOp::create(builder, loc, rt.i64(), value);
  case 'p':
    return LLVM::PtrToIntOp::create(builder, loc, rt.i64(), value);
  default:
    return value;
  }
}

static LLVM::LLVMFuncOp emitFfiWrapper(ConversionPatternRewriter &rw,
                                       Location loc, StringRef signature,
                                       Runtime &rt,
                                       LLVM::LLVMFuncOp linkedSymbol) {
  std::string name = ("tsjs.ffi." + signature).str();
  if (linkedSymbol)
    name = ("tsjs.ffi.linked." + linkedSymbol.getSymName() + "." + signature)
               .str();
  if (auto previous = rt.module.lookupSymbol<LLVM::LLVMFuncOp>(name))
    return previous;

  OpBuilder::InsertionGuard guard(rw);
  rw.setInsertionPointToStart(rt.module.getBody());
  auto type = LLVM::LLVMFunctionType::get(
      rt.i64(), {rt.i64(), rt.i64(), rt.ptr(), rt.i64(), rt.i64()});
  auto function =
      LLVM::LLVMFuncOp::create(rw, loc, name, type, LLVM::Linkage::Internal);
  Block *entry = function.addEntryBlock(rw);
  Block *failure = rw.createBlock(&function.getBody());
  Block *prepareArgs = rw.createBlock(&function.getBody());
  rw.setInsertionPointToStart(entry);
  StringRef arguments = signature.drop_front();
  Value count = rt.constI64(rw, loc, arguments.size());
  Value zero = LLVM::ZeroOp::create(rw, loc, rt.ptr());
  Value one = rt.constI64(rw, loc, 1);
  Value bits = LLVM::AllocaOp::create(rw, loc, rt.ptr(), rt.i64(), one, 8);
  size_t pointerCount = arguments.count('p');
  Value temporaries;
  Value temporaryCount;
  SmallVector<Value> pointerSlots;
  if (pointerCount) {
    temporaryCount = rt.constI64(rw, loc, pointerCount);
    temporaries =
        LLVM::AllocaOp::create(rw, loc, rt.ptr(), rt.ptr(), temporaryCount, 0);
    for (size_t i = 0; i < pointerCount; ++i) {
      Value slot = LLVM::GEPOp::create(rw, loc, rt.ptr(), rt.ptr(), temporaries,
                                       ValueRange{rt.constI64(rw, loc, i)});
      LLVM::StoreOp::create(rw, loc, zero, slot);
      pointerSlots.push_back(slot);
    }
  }
  auto cleanup = [&] {
    if (temporaries)
      rt.call(rw, loc, "tsllvm_rt_ffi_free_strings", rt.voidTy(),
              {temporaries, temporaryCount});
  };

  Value target = rt.call(rw, loc, "tsllvm_rt_ffi_prepare", rt.ptr(),
                         {entry->getArgument(0), entry->getArgument(3), count});
  Value closed =
      LLVM::ICmpOp::create(rw, loc, LLVM::ICmpPredicate::eq, target, zero);
  LLVM::CondBrOp::create(rw, loc, closed, failure, ValueRange{}, prepareArgs,
                         ValueRange{});

  rw.setInsertionPointToStart(failure);
  cleanup();
  LLVM::ReturnOp::create(
      rw, loc,
      ValueRange{rt.constI64(rw, loc, rt.immediate(TSV_IMM_EXCEPTION))});

  rw.setInsertionPointToStart(prepareArgs);
  SmallVector<Value> nativeArgs;
  if (!linkedSymbol)
    nativeArgs.push_back(target);
  SmallVector<Type> nativeTypes;
  size_t pointerIndex = 0;
  for (auto [i, code] : llvm::enumerate(arguments)) {
    Value index = rt.constI64(rw, loc, i);
    Value boxed =
        rt.call(rw, loc, "tsllvm_rt_arg", rt.i64(),
                {entry->getArgument(2), entry->getArgument(3), index});
    Value temporary = code == 'p' ? pointerSlots[pointerIndex++] : zero;
    Value converted =
        rt.call(rw, loc, "tsllvm_rt_ffi_convert", rt.i32(),
                {boxed, rt.constI64(rw, loc, code), index, bits, temporary});
    Value invalid = LLVM::ICmpOp::create(rw, loc, LLVM::ICmpPredicate::eq,
                                         converted, rt.constI32(rw, loc, 0));
    Block *convertBlock = rw.getInsertionBlock();
    Block *next = rw.createBlock(&function.getBody());
    rw.setInsertionPointToEnd(convertBlock);
    LLVM::CondBrOp::create(rw, loc, invalid, failure, ValueRange{}, next,
                           ValueRange{});
    rw.setInsertionPointToStart(next);
    Value raw = LLVM::LoadOp::create(rw, loc, rt.i64(), bits);
    nativeArgs.push_back(ffiFromBits(rw, loc, raw, code, rt));
    nativeTypes.push_back(ffiNativeType(code, rt, rw));
  }

  char returnCode = signature.front();
  auto call = linkedSymbol
                  ? LLVM::CallOp::create(rw, loc, linkedSymbol, nativeArgs)
                  : LLVM::CallOp::create(
                        rw, loc,
                        LLVM::LLVMFunctionType::get(
                            ffiNativeType(returnCode, rt, rw), nativeTypes),
                        nativeArgs);
  cleanup();
  Value result;
  if (returnCode == 'v') {
    result = rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED));
  } else {
    Value raw = ffiToBits(rw, loc, call.getResult(), returnCode, rt);
    result = rt.call(rw, loc, "tsllvm_rt_ffi_box", rt.i64(),
                     {rt.constI64(rw, loc, returnCode), raw});
  }
  LLVM::ReturnOp::create(rw, loc, ValueRange{result});
  return function;
}

struct FfiOpenLowering : RtPattern<dyn::FfiOpenOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::FfiOpenOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    SmallVector<std::pair<StringRef, StringRef>> entries;
    for (Attribute attribute : op.getEntries()) {
      auto string = dyn_cast<StringAttr>(attribute);
      if (!string)
        return op.emitOpError(
            "expected a string in the native signature table");
      auto [name, signature] = string.getValue().split(':');
      if (name.empty() || name.contains('\0') || signature.empty() ||
          !ffiNativeType(signature.front(), rt, rw) ||
          !llvm::all_of(signature.drop_front(), [&](char code) {
            return code != 'v' && ffiNativeType(code, rt, rw);
          }))
        return op.emitOpError("invalid native symbol or signature");
      entries.emplace_back(name, signature);
    }

    Location loc = op.getLoc();
    Value argv = rt.stackArgs(rw, op, adaptor.getArgs());
    if (!argv)
      return op.emitOpError("requires a function body");
    Value state = rt.call(rw, loc, "tsllvm_rt_ffi_open_begin", rt.ptr(),
                          {adaptor.getCallee(), argv,
                           rt.constI64(rw, loc, adaptor.getArgs().size()),
                           rt.constI32(rw, loc, op.getLinked())});
    for (auto [name, signature] : entries) {
      LLVM::LLVMFuncOp symbol;
      Value pointer = LLVM::ZeroOp::create(rw, loc, rt.ptr());
      if (op.getLinked()) {
        if (name == "main" || name.starts_with("tsllvm_") ||
            name.starts_with("tsjs."))
          return op.emitOpError("reserved native symbol: ") << name;
        SmallVector<Type> arguments;
        for (char code : signature.drop_front())
          arguments.push_back(ffiNativeType(code, rt, rw));
        Type result = ffiNativeType(signature.front(), rt, rw);
        symbol = rt.declare(rw, name, result, arguments);
        if (symbol.getFunctionType() !=
            LLVM::LLVMFunctionType::get(result, arguments))
          return op.emitOpError("conflicting linked C ABI declarations for ")
                 << name;
        pointer = LLVM::AddressOfOp::create(rw, loc, symbol);
      }
      auto wrapper = emitFfiWrapper(rw, loc, signature, rt, symbol);
      Value code = LLVM::AddressOfOp::create(rw, loc, wrapper);
      rt.call(rw, loc, "tsllvm_rt_ffi_open_bind", rt.voidTy(),
              {state, rt.bytesPtr(rw, loc, name), code, pointer,
               rt.constI64(rw, loc, signature.size() - 1)});
    }
    rw.replaceOp(
        op, rt.call(rw, loc, "tsllvm_rt_ffi_open_finish", rt.i64(), {state}));
    return success();
  }
};
