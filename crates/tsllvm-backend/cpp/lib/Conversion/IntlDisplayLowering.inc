struct IntlDisplayValueLowering : RtPattern<dyn::IntlDisplayValueOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlDisplayValueOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto resolve = rt.declare(rw, "tsllvm_icu_resolve_display_locale", rt.ptr(),
                              {rt.ptr(), rt.i64()});
    auto lookup = rt.declare(
        rw, "tsllvm_icu_display_name", rt.i32(),
        {rt.ptr(), rt.i32(), rt.ptr(), rt.i32(), rt.ptr(), rt.ptr()});
    auto supports = rt.declare(rw, "tsllvm_icu_display_supports_locale",
                               rt.i32(), {rt.ptr()});
    auto describe = rt.declare(rw, "tsllvm_icu_display_resolved_locale",
                               rt.ptr(), {rt.ptr(), rt.i32()});
    SmallVector<Value> providers;
    for (auto provider : {canonicalize, resolve, lookup, supports, describe})
      providers.push_back(LLVM::AddressOfOp::create(rw, op.getLoc(), provider));
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_display_value",
                             rt.i64(), providers));
    return success();
  }
};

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
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto resolve = rt.declare(rw, "tsllvm_icu_resolve_display_locale", rt.ptr(),
                              {rt.ptr(), rt.i64()});
    Value canonicalizer = LLVM::AddressOfOp::create(rw, loc, canonicalize);
    Value resolver = LLVM::AddressOfOp::create(rw, loc, resolve);
    Value locale =
        rt.call(rw, loc, "tsllvm_rt_intl_display_configure", rt.i64(),
                {canonicalizer, resolver, adaptor.getLocales(),
                 adaptor.getOptions(), slot});
    Value configuration = LLVM::LoadOp::create(rw, loc, rt.i64(), slot);
    rw.replaceOp(op, {locale, configuration});
    return success();
  }
};

struct IntlDisplayAtLocaleLowering : RtPattern<dyn::IntlDisplayNameOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlDisplayNameOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto lookup = rt.declare(
        rw, "tsllvm_icu_display_name", rt.i32(),
        {rt.ptr(), rt.i32(), rt.ptr(), rt.i32(), rt.ptr(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, loc, lookup);
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_intl_display_name", rt.i64(),
                             {provider, adaptor.getLocale(),
                              adaptor.getConfiguration(), adaptor.getCode()}));
    return success();
  }
};
