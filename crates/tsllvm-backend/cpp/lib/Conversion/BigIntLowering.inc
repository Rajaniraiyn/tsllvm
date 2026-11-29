struct BigIntLowering : RtPattern<dyn::BigIntOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::BigIntOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    StringRef text = op.getValue();
    int64_t small;
    constexpr int64_t limit = INT64_C(1) << 47;
    if (!text.getAsInteger(10, small) && small >= -limit && small < limit) {
      uint64_t tag =
          rt.useJscEncoding ? TSV_JSC_SMALL_BIGINT : TSV_NANBOX_SMALL_BIGINT;
      rw.replaceOp(op, rt.constI64(rw, loc, tag | (small & TSV_POINTER_MASK)));
      return success();
    }
    Value cache = rt.cacheSlot(rw, loc);
    Value bytes = rt.bytesPtr(rw, loc, text);
    Value length = rt.constI64(rw, loc, text.size());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_bigint_lit", rt.i64(),
                             {cache, bytes, length}));
    return success();
  }
};

struct BigIntConstructorLowering : RtPattern<dyn::BigIntConstructorOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::BigIntConstructorOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_bigint_constructor",
                             rt.i64(), {}));
    return success();
  }
};

struct JsonObjectLowering : RtPattern<dyn::JsonObjectOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::JsonObjectOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(
        op, rt.call(rw, op.getLoc(), "tsllvm_rt_json_object", rt.i64(), {}));
    return success();
  }
};
