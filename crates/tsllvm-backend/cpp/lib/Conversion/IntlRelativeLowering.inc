namespace {

struct IntlRelativeConfigureLowering : RtPattern<dyn::IntlRelativeConfigureOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlRelativeConfigureOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value undefined = rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED));
    Value flagsSlot = rt.stackArgs(rw, op, ValueRange{undefined});
    if (!flagsSlot)
      return rw.notifyMatchFailure(op, "expected a function body");
    auto canonicalize =
        TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_locale_canonicalize);
    auto resolve =
        TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_resolve_relative_locale);
    Value canonicalizer = LLVM::AddressOfOp::create(rw, loc, canonicalize);
    Value resolver = LLVM::AddressOfOp::create(rw, loc, resolve);
    Value locale = rt.call(rw, loc, "tsllvm_rt_intl_relative_configure",
                           {canonicalizer, resolver, adaptor.getLocales(),
                            adaptor.getOptions(), flagsSlot});
    Value flags = LLVM::LoadOp::create(rw, loc, rt.i64(), flagsSlot);
    rw.replaceOp(op, {locale, flags});
    return success();
  }
};

struct IntlRelativeAtLocaleLowering : RtPattern<dyn::IntlRelativeAtLocaleOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlRelativeAtLocaleOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    bool parts = op.getParts();
    auto format =
        parts ? TSLLVM_DECLARE_PROVIDER(rt, rw,
                                        tsllvm_icu_relative_parts_at_locale)
              : TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_relative_at_locale);
    Value provider = LLVM::AddressOfOp::create(rw, loc, format);
    rw.replaceOp(op, rt.call(rw, loc,
                             parts ? "tsllvm_rt_intl_relative_parts_at_locale"
                                   : "tsllvm_rt_intl_relative_at_locale",
                             {provider, adaptor.getLocale(), adaptor.getFlags(),
                              adaptor.getValue(), adaptor.getUnit()}));
    return success();
  }
};

} // namespace

void populateIntlRelativePatterns(const TypeConverter &converter,
                                  RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<IntlRelativeConfigureLowering, IntlRelativeAtLocaleLowering>(
      converter, patterns.getContext(), rt);
}
