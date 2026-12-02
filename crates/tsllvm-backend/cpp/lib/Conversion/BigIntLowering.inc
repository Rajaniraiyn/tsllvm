namespace {

struct BigIntLowering : RtPattern<dyn::BigIntOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::BigIntOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    StringRef text = op.getValue();
    int64_t small;
    constexpr int64_t limit = INT64_C(1) << 47;
    if (!text.getAsInteger(10, small) && small >= -limit && small < limit) {
      uint64_t tag = rt.options.useJscEncoding ? TSV_JSC_SMALL_BIGINT
                                               : TSV_NANBOX_SMALL_BIGINT;
      rw.replaceOp(op, rt.constI64(rw, loc, tag | (small & TSV_POINTER_MASK)));
      return success();
    }
    Value cache = rt.cacheSlot(rw, loc, TSLLVM_BOXED_CACHE_PREFIX);
    Value bytes = rt.bytesPtr(rw, loc, text);
    Value length = rt.constI64(rw, loc, text.size());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_bigint_lit", rt.i64(),
                             {cache, bytes, length}));
    return success();
  }
};

} // namespace

void populateBigIntPatterns(const TypeConverter &converter,
                            RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<BigIntLowering>(converter, patterns.getContext(), rt);
}
