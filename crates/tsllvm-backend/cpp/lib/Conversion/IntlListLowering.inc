struct IntlListResolveLocaleLowering : RtPattern<dyn::IntlListResolveLocaleOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlListResolveLocaleOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto resolve = rt.declare(rw, "tsllvm_icu_resolve_list_locale", rt.ptr(),
                              {rt.ptr(), rt.i64()});
    Value canonicalizer = LLVM::AddressOfOp::create(rw, loc, canonicalize);
    Value resolver = LLVM::AddressOfOp::create(rw, loc, resolve);
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_intl_list_resolve_locale",
                             rt.i64(),
                             {canonicalizer, resolver, adaptor.getLocales(),
                              adaptor.getOptions()}));
    return success();
  }
};

struct IntlListStyleLowering : RtPattern<dyn::IntlListStyleOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlListStyleOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_list_style",
                             rt.i64(), {adaptor.getOptions()}));
    return success();
  }
};

struct IntlListAtLocaleLowering : RtPattern<dyn::IntlListAtLocaleOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlListAtLocaleOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    bool parts = op.getParts();
    auto format =
        parts ? rt.declare(rw, "tsllvm_icu_list_parts_at_locale", rt.i32(),
                           {rt.ptr(), rt.ptr(), rt.i32(), rt.i32(), rt.ptr(),
                            rt.ptr()})
              : rt.declare(rw, "tsllvm_icu_list_at_locale", rt.ptr(),
                           {rt.ptr(), rt.ptr(), rt.i32(), rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, loc, format);
    rw.replaceOp(op, rt.call(rw, loc,
                             parts ? "tsllvm_rt_intl_list_parts_at_locale"
                                   : "tsllvm_rt_intl_list_at_locale",
                             rt.i64(),
                             {provider, adaptor.getLocale(),
                              adaptor.getOptions(), adaptor.getIterable()}));
    return success();
  }
};

struct IntlListValueLowering : RtPattern<dyn::IntlListValueOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlListValueOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    (void)adaptor;
    Location loc = op.getLoc();
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto resolve = rt.declare(rw, "tsllvm_icu_resolve_list_locale", rt.ptr(),
                              {rt.ptr(), rt.i64()});
    auto format =
        rt.declare(rw, "tsllvm_icu_list_at_locale", rt.ptr(),
                   {rt.ptr(), rt.ptr(), rt.i32(), rt.i32(), rt.ptr()});
    auto parts = rt.declare(
        rw, "tsllvm_icu_list_parts_at_locale", rt.i32(),
        {rt.ptr(), rt.ptr(), rt.i32(), rt.i32(), rt.ptr(), rt.ptr()});
    auto supports =
        rt.declare(rw, "tsllvm_icu_list_supports_locale", rt.i32(), {rt.ptr()});
    SmallVector<Value> providers;
    for (auto provider : {canonicalize, resolve, format, parts, supports})
      providers.push_back(LLVM::AddressOfOp::create(rw, loc, provider));
    rw.replaceOp(
        op, rt.call(rw, loc, "tsllvm_rt_intl_list_value", rt.i64(), providers));
    return success();
  }
};
