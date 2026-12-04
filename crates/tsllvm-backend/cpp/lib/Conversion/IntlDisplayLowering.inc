namespace {

struct IntlDisplayConfigureLowering : RtPattern<dyn::IntlDisplayConfigureOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlDisplayConfigureOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value undefined = rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED));
    Value slot = rt.stackArgs(rw, op, ValueRange{undefined});
    if (!slot)
      return rw.notifyMatchFailure(op, "expected a function body");
    auto canonicalize =
        TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_locale_canonicalize);
    auto resolve =
        TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_resolve_display_locale);
    Value canonicalizer = LLVM::AddressOfOp::create(rw, loc, canonicalize);
    Value resolver = LLVM::AddressOfOp::create(rw, loc, resolve);
    Value locale = rt.call(rw, loc, "tsllvm_rt_intl_display_configure",
                           {canonicalizer, resolver, adaptor.getLocales(),
                            adaptor.getOptions(), slot});
    Value configuration = LLVM::LoadOp::create(rw, loc, rt.i64(), slot);
    rw.replaceOp(op, {locale, configuration});
    return success();
  }
};

} // namespace

void populateIntlDisplayPatterns(const TypeConverter &converter,
                                 RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<IntlDisplayConfigureLowering>(converter, patterns.getContext(),
                                             rt);
}
