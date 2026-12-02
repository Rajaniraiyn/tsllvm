namespace {

struct IntlLocaleValuesLowering : RtPattern<dyn::IntlLocaleValuesOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlLocaleValuesOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto values = rt.declare(rw, "tsllvm_icu_locale_values", rt.i32(),
                             {rt.ptr(), rt.i32(), rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, loc, values);
    Value query = rt.constI32(rw, loc, op.getQuery());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_intl_locale_values", rt.i64(),
                             {provider, adaptor.getLocale(), query}));
    return success();
  }
};

struct IntlLocaleInfoLowering : RtPattern<dyn::IntlLocaleInfoOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlLocaleInfoOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    bool week = op.getWeek();
    auto provider = week ? rt.declare(rw, "tsllvm_icu_locale_week", rt.i32(),
                                      {rt.ptr(), rt.ptr()})
                         : rt.declare(rw, "tsllvm_icu_locale_text_direction",
                                      rt.i32(), {rt.ptr()});
    Value entry = LLVM::AddressOfOp::create(rw, loc, provider);
    rw.replaceOp(op, rt.call(rw, loc,
                             week ? "tsllvm_rt_intl_locale_week_info"
                                  : "tsllvm_rt_intl_locale_text_info",
                             rt.i64(), {entry, adaptor.getLocale()}));
    return success();
  }
};

} // namespace

void populateIntlLocalePatterns(const TypeConverter &converter,
                                RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<IntlLocaleValuesLowering, IntlLocaleInfoLowering>(
      converter, patterns.getContext(), rt);
}
