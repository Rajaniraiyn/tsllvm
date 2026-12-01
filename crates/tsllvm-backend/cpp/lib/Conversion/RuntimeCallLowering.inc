static void appendRuntimeAttribute(Runtime &rt, OpBuilder &builder,
                                   Location loc, SmallVectorImpl<Value> &args,
                                   uint64_t value) {
  args.push_back(rt.constI64(builder, loc, value));
}

static void appendRuntimeAttribute(Runtime &rt, OpBuilder &builder,
                                   Location loc, SmallVectorImpl<Value> &args,
                                   StringRef value) {
  args.push_back(rt.bytesPtr(builder, loc, value));
  args.push_back(rt.constI64(builder, loc, value.size()));
}

struct RuntimeCallProvider {
  StringRef symbol;
  LLVM::LLVMFuncOp (*declare)(Runtime &, OpBuilder &, StringRef);
};

template <typename Signature>
static constexpr RuntimeCallProvider runtimeCallProvider(StringRef symbol) {
  return {symbol, [](Runtime &rt, OpBuilder &builder, StringRef name) {
            return declareLayout(rt, builder, name,
                                 static_cast<Signature>(nullptr));
          }};
}

// Lower operations whose operands already match the native ABI. Prepend
// fixed provider addresses or append an attribute when the call requires it.
template <typename Op, auto Attribute = nullptr, typename Entry = void>
struct RuntimeCallLowering : RtPattern<Op> {
  using RtPattern<Op>::rt;
  using typename RtPattern<Op>::OpAdaptor;

  RuntimeCallLowering(const TypeConverter &converter, MLIRContext *ctx,
                      Runtime &rt, StringRef entry,
                      ArrayRef<RuntimeCallProvider> providers = {})
      : RtPattern<Op>(converter, ctx, rt), entry(entry), providers(providers) {}

  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    SmallVector<Value> args;
    for (const auto &provider : providers) {
      auto function = provider.declare(rt, rw, provider.symbol);
      args.push_back(LLVM::AddressOfOp::create(rw, loc, function));
    }
    auto operands = adaptor.getOperands();
    args.append(operands.begin(), operands.end());
    if constexpr (Attribute != nullptr)
      appendRuntimeAttribute(rt, rw, loc, args, (op.*Attribute)());

    unsigned results = op->getNumResults();
    assert(results <= 1 && "expected at most one native result");
    Value value;
    if constexpr (std::is_void_v<Entry>) {
      Type result = results ? this->getTypeConverter()->convertType(
                                  op->getResult(0).getType())
                            : rt.voidTy();
      value = rt.call(rw, loc, entry, result, args);
    } else {
      value = callLayout(rt, rw, loc, entry, static_cast<Entry>(nullptr), args);
    }
    if (results)
      rw.replaceOp(op, value);
    else
      rw.eraseOp(op);
    return success();
  }

  StringRef entry;
  SmallVector<RuntimeCallProvider, 0> providers;
};
