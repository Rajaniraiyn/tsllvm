namespace {

struct IntlLocaleValuesLowering : RtPattern<dyn::IntlLocaleValuesOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlLocaleValuesOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto values = TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_locale_values);
    Value provider = LLVM::AddressOfOp::create(rw, loc, values);
    Value query = rt.constI32(rw, loc, op.getQuery());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_intl_locale_values",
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
    auto provider =
        week
            ? TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_locale_week)
            : TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_locale_text_direction);
    Value entry = LLVM::AddressOfOp::create(rw, loc, provider);
    rw.replaceOp(op, rt.call(rw, loc,
                             week ? "tsllvm_rt_intl_locale_week_info"
                                  : "tsllvm_rt_intl_locale_text_info",
                             {entry, adaptor.getLocale()}));
    return success();
  }
};

} // namespace

void populateIntlLocalePatterns(const TypeConverter &converter,
                                RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<IntlLocaleValuesLowering, IntlLocaleInfoLowering>(
      converter, patterns.getContext(), rt);
}
