static SmallVector<Value>
date_configuration_providers(Runtime &rt, ConversionPatternRewriter &rw,
                             Location loc) {
  auto canonicalize =
      TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_locale_canonicalize);
  auto locale =
      TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_configure_date_locale);
  auto zone = TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_resolve_date_zone);
  auto prime =
      TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_date_prime_default_zone);
  SmallVector<Value> providers;
  for (auto descriptor : {canonicalize, locale, zone, prime})
    providers.push_back(LLVM::AddressOfOp::create(rw, loc, descriptor));
  return providers;
}

static Value date_options_provider(Runtime &rt, ConversionPatternRewriter &rw,
                                   Location loc) {
  auto format = TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_date_with_options);
  return LLVM::AddressOfOp::create(rw, loc, format);
}

static Value date_parts_provider(Runtime &rt, ConversionPatternRewriter &rw,
                                 Location loc) {
  auto parts = TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_date_parts);
  return LLVM::AddressOfOp::create(rw, loc, parts);
}

static Value date_range_provider(Runtime &rt, ConversionPatternRewriter &rw,
                                 Location loc) {
  auto range = TSLLVM_DECLARE_PROVIDER(rt, rw, tsllvm_icu_date_range);
  return LLVM::AddressOfOp::create(rw, loc, range);
}

namespace {

struct IntlDateConfigureLowering : RtPattern<dyn::IntlDateConfigureOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlDateConfigureOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value undefined = rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED));
    Value fields = rt.stackArgs(rw, op, ValueRange{undefined});
    Value zone = rt.stackArgs(rw, op, ValueRange{undefined});
    Value flags = rt.stackArgs(rw, op, ValueRange{undefined});
    if (!fields || !zone || !flags)
      return rw.notifyMatchFailure(op, "expected a function body");
    SmallVector<Value> args = date_configuration_providers(rt, rw, loc);
    args.append(
        {adaptor.getLocales(), adaptor.getOptions(), fields, zone, flags});
    Value locale = rt.call(rw, loc, "tsllvm_rt_intl_date_configure", args);
    SmallVector<Value> values{locale};
    for (Value slot : {fields, zone, flags})
      values.push_back(LLVM::LoadOp::create(rw, loc, rt.i64(), slot));
    rw.replaceOp(op, values);
    return success();
  }
};

struct IntlDateConfiguredLowering : RtPattern<dyn::IntlDateConfiguredOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlDateConfiguredOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value format;
    const char *runtime;
    if (op.getParts()) {
      format = date_parts_provider(rt, rw, loc);
      runtime = "tsllvm_rt_intl_date_parts_configured";
    } else {
      format = date_options_provider(rt, rw, loc);
      runtime = "tsllvm_rt_intl_date_configured";
    }
    rw.replaceOp(op, rt.call(rw, loc, runtime,
                             {format, adaptor.getLocale(), adaptor.getFields(),
                              adaptor.getZone(), adaptor.getFlags(),
                              adaptor.getValue()}));
    return success();
  }
};

struct IntlDateMethodOptionsLowering : RtPattern<dyn::IntlDateMethodOptionsOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlDateMethodOptionsOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    SmallVector<Value> args = date_configuration_providers(rt, rw, loc);
    args.append({date_options_provider(rt, rw, loc), adaptor.getReceiver(),
                 adaptor.getLocales(), adaptor.getOptions(),
                 rt.constI32(rw, loc, op.getMode())});
    rw.replaceOp(op,
                 rt.call(rw, loc, "tsllvm_rt_intl_date_method_options", args));
    return success();
  }
};

struct IntlDateRangeLowering : RtPattern<dyn::IntlDateRangeOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlDateRangeOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value provider = date_range_provider(rt, rw, loc);
    Value parts = rt.constI32(rw, loc, op.getParts());
    rw.replaceOp(op,
                 rt.call(rw, loc, "tsllvm_rt_intl_date_range",
                         {provider, adaptor.getLocale(), adaptor.getFields(),
                          adaptor.getZone(), adaptor.getFlags(),
                          adaptor.getStart(), adaptor.getEnd(), parts}));
    return success();
  }
};

} // namespace

void populateIntlDatePatterns(const TypeConverter &converter,
                              RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<IntlDateConfigureLowering, IntlDateConfiguredLowering,
               IntlDateMethodOptionsLowering, IntlDateRangeLowering>(
      converter, patterns.getContext(), rt);
}
