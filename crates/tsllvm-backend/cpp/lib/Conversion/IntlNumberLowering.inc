struct IntlNumberConfigureLowering : RtPattern<dyn::IntlNumberConfigureOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlNumberConfigureOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value undefined = rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED));
    Value skeletonSlot = rt.stackArgs(rw, op, ValueRange{undefined});
    if (!skeletonSlot)
      return rw.notifyMatchFailure(op, "expected a function body");
    bool retain = op.getRetainPublicLocale();
    Value publicSlot =
        retain ? rt.stackArgs(rw, op, ValueRange{undefined})
               : LLVM::ZeroOp::create(rw, loc, rt.ptr()).getResult();
    if (!publicSlot)
      return rw.notifyMatchFailure(op, "expected a function body");
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto resolve =
        rt.declare(rw, "tsllvm_icu_configure_number_locale", rt.ptr(),
                   {rt.ptr(), rt.i64(), rt.ptr(), rt.ptr()});
    auto digits =
        rt.declare(rw, "tsllvm_icu_currency_digits", rt.i32(), {rt.ptr()});
    Value canonicalizer = LLVM::AddressOfOp::create(rw, loc, canonicalize);
    Value resolver = LLVM::AddressOfOp::create(rw, loc, resolve);
    Value currencySize = LLVM::AddressOfOp::create(rw, loc, digits);
    Value service = rt.bytesPtr(rw, loc, op.getService());
    Value locale = rt.call(rw, loc, "tsllvm_rt_intl_number_configure", rt.i64(),
                           {canonicalizer, resolver, currencySize, service,
                            adaptor.getLocales(), adaptor.getOptions(),
                            skeletonSlot, publicSlot});
    Value skeleton = LLVM::LoadOp::create(rw, loc, rt.i64(), skeletonSlot);
    Value publicLocale = undefined;
    if (retain)
      publicLocale = LLVM::LoadOp::create(rw, loc, rt.i64(), publicSlot);
    rw.replaceOp(op, {locale, skeleton, publicLocale});
    return success();
  }
};

struct IntlNumberRangeLowering : RtPattern<dyn::IntlNumberRangeOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlNumberRangeOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto format = rt.declare(rw, "tsllvm_icu_number_range", rt.i32(),
                             {rt.ptr(), rt.ptr(), rt.ptr(), rt.ptr(), rt.ptr(),
                              rt.i32(), rt.ptr(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, loc, format);
    Value parts = rt.constI32(rw, loc, op.getParts());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_intl_number_range", rt.i64(),
                             {provider, adaptor.getLocale(),
                              adaptor.getPublicLocale(), adaptor.getSkeleton(),
                              adaptor.getStart(), adaptor.getEnd(), parts}));
    return success();
  }
};

struct IntlNumberConfiguredLowering : RtPattern<dyn::IntlNumberConfiguredOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlNumberConfiguredOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    bool parts = op.getParts();
    auto format =
        parts ? rt.declare(rw, "tsllvm_icu_number_parts_at_locale", rt.i32(),
                           {rt.ptr(), rt.ptr(), rw.getF64Type(), rt.ptr(),
                            rt.i32(), rt.ptr(), rt.ptr()})
              : rt.declare(rw, "tsllvm_icu_number_at_locale", rt.ptr(),
                           {rt.ptr(), rt.ptr(), rw.getF64Type(), rt.ptr(),
                            rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, loc, format);
    rw.replaceOp(op, rt.call(rw, loc,
                             parts ? "tsllvm_rt_intl_number_parts_configured"
                                   : "tsllvm_rt_intl_number_configured",
                             rt.i64(),
                             {provider, adaptor.getLocale(),
                              adaptor.getSkeleton(), adaptor.getValue()}));
    return success();
  }
};

struct IntlNumberValueLowering : RtPattern<dyn::IntlNumberValueOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlNumberValueOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    (void)adaptor;
    Location loc = op.getLoc();
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto resolve =
        rt.declare(rw, "tsllvm_icu_configure_number_locale", rt.ptr(),
                   {rt.ptr(), rt.i64(), rt.ptr(), rt.ptr()});
    auto digits =
        rt.declare(rw, "tsllvm_icu_currency_digits", rt.i32(), {rt.ptr()});
    auto format = rt.declare(
        rw, "tsllvm_icu_number_at_locale", rt.ptr(),
        {rt.ptr(), rt.ptr(), rw.getF64Type(), rt.ptr(), rt.i32(), rt.ptr()});
    auto parts = rt.declare(rw, "tsllvm_icu_number_parts_at_locale", rt.i32(),
                            {rt.ptr(), rt.ptr(), rw.getF64Type(), rt.ptr(),
                             rt.i32(), rt.ptr(), rt.ptr()});
    auto range = rt.declare(rw, "tsllvm_icu_number_range", rt.i32(),
                            {rt.ptr(), rt.ptr(), rt.ptr(), rt.ptr(), rt.ptr(),
                             rt.i32(), rt.ptr(), rt.ptr()});
    auto numbering = rt.declare(rw, "tsllvm_icu_numbering_system", rt.i32(),
                                {rt.ptr(), rt.ptr()});
    auto supports = rt.declare(rw, "tsllvm_icu_number_supports_locale",
                               rt.i32(), {rt.ptr()});
    SmallVector<Value> providers;
    for (auto descriptor : {canonicalize, resolve, digits, format, parts, range,
                            numbering, supports})
      providers.push_back(LLVM::AddressOfOp::create(rw, loc, descriptor));
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_intl_number_value", rt.i64(),
                             providers));
    return success();
  }
};
