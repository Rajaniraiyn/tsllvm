// The descriptor supplies native types at compilation time. Only argument
// checks and the loader handle remain dynamic in the generated wrapper.

namespace {

struct FfiScalar {
  unsigned bits;
  bool isFloat, isSigned;
};

// Scalar codes from tsllvm_ffi_types.def. 'c' (char) has a target-defined
// sign, so callers handle it themselves.
static std::optional<FfiScalar> ffiScalar(char code) {
  switch (code) {
#define FFI_SCALAR(js, constant, code, name, type, ...)                        \
  case code:                                                                   \
    return FfiScalar{sizeof(type) * 8, std::is_floating_point_v<type>,         \
                     std::is_signed_v<type>};
#include "tsllvm_ffi_types.def"
  default:
    return std::nullopt;
  }
}

static Type ffiNativeType(char type, Runtime &rt, OpBuilder &builder) {
  if (type == 'v')
    return rt.voidTy();
  if (type == 'p')
    return rt.ptr();
  if (type == 'c')
    return builder.getI8Type();
  auto scalar = ffiScalar(type);
  if (!scalar)
    return {};
  if (scalar->isFloat)
    return scalar->bits == 32 ? Type(builder.getF32Type())
                              : Type(builder.getF64Type());
  return builder.getIntegerType(scalar->bits);
}

static Value ffiFromBits(OpBuilder &builder, Location loc, Value bits,
                         char code, Runtime &rt) {
  Type type = ffiNativeType(code, rt, builder);
  if (code == 'p')
    return LLVM::IntToPtrOp::create(builder, loc, type, bits);
  if (type && type.isF64())
    return LLVM::BitcastOp::create(builder, loc, type, bits);
  if (type && type.isF32()) {
    Value raw = LLVM::TruncOp::create(builder, loc, rt.i32(), bits);
    return LLVM::BitcastOp::create(builder, loc, type, raw);
  }
  if (type && type.isInteger() && type.getIntOrFloatBitWidth() < 64)
    return LLVM::TruncOp::create(builder, loc, type, bits);
  return bits;
}

static Value ffiToBits(OpBuilder &builder, Location loc, Value value, char code,
                       Runtime &rt) {
  Type type = value.getType();
  if (code == 'p')
    return LLVM::PtrToIntOp::create(builder, loc, rt.i64(), value);
  if (type.isF64())
    return LLVM::BitcastOp::create(builder, loc, rt.i64(), value);
  if (type.isF32())
    value = LLVM::BitcastOp::create(builder, loc, rt.i32(), value);
  if (value.getType().isInteger() &&
      value.getType().getIntOrFloatBitWidth() < 64)
    return LLVM::ZExtOp::create(builder, loc, rt.i64(), value);
  return value;
}

// LLVM integer types are signless. These attributes carry the target C ABI's
// sign/zero extension contract on both external declarations and call sites.
static StringRef ffiIntegerExtension(char code, const llvm::Triple &target) {
  bool extends32 = false;
  switch (target.getArch()) {
  case llvm::Triple::riscv64:
  case llvm::Triple::loongarch64:
  case llvm::Triple::mips64:
  case llvm::Triple::mips64el:
    if (code == 'i' || code == 'I')
      return "llvm.signext";
    break;
  case llvm::Triple::ppc64:
  case llvm::Triple::ppc64le:
  case llvm::Triple::systemz:
  case llvm::Triple::sparcv9:
    extends32 = true;
    break;
  case llvm::Triple::x86_64:
    if (target.isOSWindows())
      return {};
    break;
  case llvm::Triple::aarch64:
    if (target.isOSDarwin())
      break;
    [[fallthrough]];
  default:
    return {};
  }
  if (code == 'c')
    switch (target.getArch()) {
    case llvm::Triple::riscv64:
    case llvm::Triple::ppc64:
    case llvm::Triple::ppc64le:
    case llvm::Triple::systemz:
      return "llvm.zeroext";
    default:
      return "llvm.signext";
    }
  auto scalar = ffiScalar(code);
  if (!scalar || scalar->isFloat || scalar->bits > 32 ||
      (scalar->bits == 32 && !extends32))
    return {};
  return scalar->isSigned ? "llvm.signext" : "llvm.zeroext";
}

struct FfiAbiAttributes {
  ArrayAttr arguments;
  ArrayAttr results;
};

static FfiAbiAttributes ffiAbiAttributes(StringRef signature, Runtime &rt,
                                         OpBuilder &builder) {
  auto triple = rt.module->getAttrOfType<StringAttr>(
      LLVM::LLVMDialect::getTargetTripleAttrName());
  llvm::Triple target(
      triple ? triple.getValue()
             : llvm::StringRef(llvm::sys::getDefaultTargetTriple()));
  auto attributes = [&](char code) -> DictionaryAttr {
    StringRef extension = ffiIntegerExtension(code, target);
    if (extension.empty())
      return builder.getDictionaryAttr({});
    return builder.getDictionaryAttr(
        {builder.getNamedAttr(extension, builder.getUnitAttr())});
  };
  FfiAbiAttributes abi;
  SmallVector<Attribute> args;
  for (char code : signature.drop_front())
    args.push_back(attributes(code));
  if (llvm::any_of(args, [](Attribute attr) {
        return !cast<DictionaryAttr>(attr).empty();
      }))
    abi.arguments = builder.getArrayAttr(args);
  auto result = attributes(signature.front());
  if (!result.empty())
    abi.results = builder.getArrayAttr({result});
  return abi;
}

static LLVM::LLVMFuncOp emitFfiWrapper(ConversionPatternRewriter &rw,
                                       Location loc, StringRef signature,
                                       Runtime &rt,
                                       LLVM::LLVMFuncOp linkedSymbol,
                                       FfiAbiAttributes abi) {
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
  if (abi.arguments)
    call.setArgAttrsAttr(abi.arguments);
  if (abi.results)
    call.setResAttrsAttr(abi.results);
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
      if ((name == "!type" || name == "!value") && !signature.empty() &&
          !signature.contains('\0')) {
        entries.emplace_back(name, signature);
        continue;
      }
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
      if (name == "!type" || name == "!value") {
        rt.call(rw, loc, "tsllvm_rt_ffi_open_error", rt.voidTy(),
                {state, rt.constI32(rw, loc, name == "!type"),
                 rt.bytesPtr(rw, loc, signature)});
        break;
      }
      FfiAbiAttributes abi = ffiAbiAttributes(signature, rt, rw);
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
        bool exists =
            static_cast<bool>(rt.module.lookupSymbol<LLVM::LLVMFuncOp>(name));
        symbol = rt.declare(rw, name, result, arguments);
        if (symbol.getFunctionType() !=
                LLVM::LLVMFunctionType::get(result, arguments) ||
            (exists && (symbol.getArgAttrsAttr() != abi.arguments ||
                        symbol.getResAttrsAttr() != abi.results)))
          return op.emitOpError("conflicting linked C ABI declarations for ")
                 << name;
        if (abi.arguments)
          symbol.setArgAttrsAttr(abi.arguments);
        if (abi.results)
          symbol.setResAttrsAttr(abi.results);
        pointer = LLVM::AddressOfOp::create(rw, loc, symbol);
      }
      auto wrapper = emitFfiWrapper(rw, loc, signature, rt, symbol, abi);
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

} // namespace

void populateFfiPatterns(const TypeConverter &converter,
                         RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<FfiOpenLowering>(converter, patterns.getContext(), rt);
}
