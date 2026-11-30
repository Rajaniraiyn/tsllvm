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

// Lower operations whose operands already match the native ABI, optionally
// appending an integer or a string span from an attribute.
template <typename Op, auto Attribute = nullptr, typename Entry = void>
struct RuntimeCallLowering : RtPattern<Op> {
  using RtPattern<Op>::rt;
  using typename RtPattern<Op>::OpAdaptor;

  RuntimeCallLowering(const TypeConverter &converter, MLIRContext *ctx,
                      Runtime &rt, StringRef entry)
      : RtPattern<Op>(converter, ctx, rt), entry(entry) {}

  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    SmallVector<Value> args(adaptor.getOperands());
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
};
