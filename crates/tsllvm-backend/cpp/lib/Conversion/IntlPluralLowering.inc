struct IntlPluralConfigureLowering : RtPattern<dyn::IntlPluralConfigureOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlPluralConfigureOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value undefined = rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED));
    Value skeletonSlot = rt.stackArgs(rw, op, ValueRange{undefined});
    Value ordinalSlot = rt.stackArgs(rw, op, ValueRange{undefined});
    if (!skeletonSlot || !ordinalSlot)
      return rw.notifyMatchFailure(op, "expected a function body");
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto resolve = rt.declare(rw, "tsllvm_icu_resolve_plural_locale", rt.ptr(),
                              {rt.ptr(), rt.i64()});
    Value canonicalizer = LLVM::AddressOfOp::create(rw, loc, canonicalize);
    Value resolver = LLVM::AddressOfOp::create(rw, loc, resolve);
    Value locale = rt.call(rw, loc, "tsllvm_rt_intl_plural_configure", rt.i64(),
                           {canonicalizer, resolver, adaptor.getLocales(),
                            adaptor.getOptions(), skeletonSlot, ordinalSlot});
    Value skeleton = LLVM::LoadOp::create(rw, loc, rt.i64(), skeletonSlot);
    Value ordinal = LLVM::LoadOp::create(rw, loc, rt.i64(), ordinalSlot);
    rw.replaceOp(op, {locale, skeleton, ordinal});
    return success();
  }
};

struct IntlPluralAtLocaleLowering : RtPattern<dyn::IntlPluralAtLocaleOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlPluralAtLocaleOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto select =
        rt.declare(rw, "tsllvm_icu_plural_at_locale", rt.i32(),
                   {rt.ptr(), rt.ptr(), rt.i32(), rw.getF64Type(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, loc, select);
    rw.replaceOp(op,
                 rt.call(rw, loc, "tsllvm_rt_intl_plural_at_locale", rt.i64(),
                         {provider, adaptor.getLocale(), adaptor.getSkeleton(),
                          adaptor.getOrdinal(), adaptor.getValue()}));
    return success();
  }
};

struct IntlPluralRangeLowering : RtPattern<dyn::IntlPluralRangeOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlPluralRangeOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto select = rt.declare(rw, "tsllvm_icu_plural_range", rt.i32(),
                             {rt.ptr(), rt.ptr(), rt.i32(), rw.getF64Type(),
                              rw.getF64Type(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, loc, select);
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_intl_plural_range", rt.i64(),
                             {provider, adaptor.getLocale(),
                              adaptor.getSkeleton(), adaptor.getOrdinal(),
                              adaptor.getStart(), adaptor.getEnd()}));
    return success();
  }
};

struct IntlPluralValueLowering : RtPattern<dyn::IntlPluralValueOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlPluralValueOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    (void)adaptor;
    Location loc = op.getLoc();
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto resolve = rt.declare(rw, "tsllvm_icu_resolve_plural_locale", rt.ptr(),
                              {rt.ptr(), rt.i64()});
    auto select =
        rt.declare(rw, "tsllvm_icu_plural_at_locale", rt.i32(),
                   {rt.ptr(), rt.ptr(), rt.i32(), rw.getF64Type(), rt.ptr()});
    auto range = rt.declare(rw, "tsllvm_icu_plural_range", rt.i32(),
                            {rt.ptr(), rt.ptr(), rt.i32(), rw.getF64Type(),
                             rw.getF64Type(), rt.ptr()});
    auto categories = rt.declare(rw, "tsllvm_icu_plural_categories", rt.i32(),
                                 {rt.ptr(), rt.i32()});
    auto supports = rt.declare(rw, "tsllvm_icu_plural_supports_locale",
                               rt.i32(), {rt.ptr()});
    SmallVector<Value> providers;
    for (auto provider :
         {canonicalize, resolve, select, range, categories, supports})
      providers.push_back(LLVM::AddressOfOp::create(rw, loc, provider));
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_intl_plural_value", rt.i64(),
                             providers));
    return success();
  }
};
