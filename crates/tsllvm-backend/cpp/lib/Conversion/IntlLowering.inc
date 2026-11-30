struct IntlCanonicalizeLocalesLowering
    : RtPattern<dyn::IntlCanonicalizeLocalesOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlCanonicalizeLocalesOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto locale = rt.declare(rw, "tsllvm_icu_locale_canonicalize", rt.i32(),
                             {rt.ptr(), rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), locale);
    rw.replaceOp(op,
                 rt.call(rw, op.getLoc(), "tsllvm_rt_intl_canonicalize_locales",
                         rt.i64(), {provider, adaptor.getLocales()}));
    return success();
  }
};
