namespace {

struct IntlListAtLocaleLowering : RtPattern<dyn::IntlListAtLocaleOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlListAtLocaleOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    bool parts = op.getParts();
    auto format =
        parts ? TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_list_parts_at_locale)
              : TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_list_at_locale);
    Value provider = LLVM::AddressOfOp::create(rw, loc, format);
    rw.replaceOp(op, rt.call(rw, loc,
                             parts ? "tsllvm_rt_intl_list_parts_at_locale"
                                   : "tsllvm_rt_intl_list_at_locale",
                             {provider, adaptor.getLocale(),
                              adaptor.getOptions(), adaptor.getIterable()}));
    return success();
  }
};

} // namespace

void populateIntlListPatterns(const TypeConverter &converter,
                              RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<IntlListAtLocaleLowering>(converter, patterns.getContext(), rt);
}
