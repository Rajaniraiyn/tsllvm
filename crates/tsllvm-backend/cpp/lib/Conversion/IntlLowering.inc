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

struct IntlCanonicalizerValueLowering
    : RtPattern<dyn::IntlCanonicalizerValueOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlCanonicalizerValueOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    (void)adaptor;
    auto locale = rt.declare(rw, "tsllvm_icu_locale_canonicalize", rt.i32(),
                             {rt.ptr(), rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), locale);
    rw.replaceOp(op,
                 rt.call(rw, op.getLoc(), "tsllvm_rt_intl_canonicalizer_value",
                         rt.i64(), {provider}));
    return success();
  }
};

struct IntlNumberEnUSLowering : RtPattern<dyn::IntlNumberEnUSOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlNumberEnUSOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    if (op.getParts()) {
      Location loc = op.getLoc();
      auto format = rt.declare(
          rw, "tsllvm_icu_number_parts_en_us", rt.i32(),
          {rt.ptr(), rw.getF64Type(), rt.ptr(), rt.i32(), rt.ptr(), rt.ptr()});
      Value provider = LLVM::AddressOfOp::create(rw, loc, format);
      auto skeleton = op.getSkeletonAttr();
      Value options = skeleton
                          ? rt.bytesPtr(rw, loc, skeleton.getValue())
                          : LLVM::ZeroOp::create(rw, loc, rt.ptr()).getResult();
      rw.replaceOp(op,
                   rt.call(rw, loc, "tsllvm_rt_intl_number_parts_en_us",
                           rt.i64(), {provider, options, adaptor.getValue()}));
      return success();
    }
    if (auto skeleton = op.getSkeletonAttr()) {
      auto format =
          rt.declare(rw, "tsllvm_icu_number_with_skeleton_en_us", rt.ptr(),
                     {rt.ptr(), rw.getF64Type(), rt.ptr(), rt.i32(), rt.ptr()});
      Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), format);
      Value options = rt.bytesPtr(rw, op.getLoc(), skeleton.getValue());
      rw.replaceOp(op,
                   rt.call(rw, op.getLoc(),
                           "tsllvm_rt_intl_number_with_skeleton_en_us",
                           rt.i64(), {provider, options, adaptor.getValue()}));
      return success();
    }
    auto format = rt.declare(rw, "tsllvm_icu_number_en_us", rt.ptr(),
                             {rw.getF64Type(), rt.ptr(), rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), format);
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_number_en_us",
                             rt.i64(), {provider, adaptor.getValue()}));
    return success();
  }
};

struct IntlLocaleService {
  llvm::StringRef profile;
  const char *resolve;
  const char *supports;
  const char *method;
};

static const IntlLocaleService *intl_locale_service(llvm::StringRef profile) {
  static constexpr IntlLocaleService services[] = {
      {"number", "tsllvm_icu_resolve_number_locale",
       "tsllvm_icu_number_supports_locale",
       "Intl.NumberFormat.supportedLocalesOf"},
      {"collator", "tsllvm_icu_resolve_collator_locale",
       "tsllvm_icu_collator_supports_locale",
       "Intl.Collator.supportedLocalesOf"},
      {"date", "tsllvm_icu_resolve_date_locale",
       "tsllvm_icu_date_supports_locale",
       "Intl.DateTimeFormat.supportedLocalesOf"},
      {"plural", "tsllvm_icu_resolve_plural_locale",
       "tsllvm_icu_plural_supports_locale",
       "Intl.PluralRules.supportedLocalesOf"},
      {"segmenter", "tsllvm_icu_resolve_segmenter_locale",
       "tsllvm_icu_segmenter_supports_locale",
       "Intl.Segmenter.supportedLocalesOf"},
      {"display", "tsllvm_icu_resolve_display_locale",
       "tsllvm_icu_display_supports_locale",
       "Intl.DisplayNames.supportedLocalesOf"},
  };
  for (const auto &service : services)
    if (service.profile == profile)
      return &service;
  return nullptr;
}

struct IntlResolveLocaleLowering : RtPattern<dyn::IntlResolveLocaleOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlResolveLocaleOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    const auto *service = intl_locale_service(op.getService());
    if (!service)
      return rw.notifyMatchFailure(op, "unknown Intl locale resolver");
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto resolve =
        rt.declare(rw, service->resolve, rt.ptr(), {rt.ptr(), rt.i64()});
    Value canonicalizer =
        LLVM::AddressOfOp::create(rw, op.getLoc(), canonicalize);
    Value resolver = LLVM::AddressOfOp::create(rw, op.getLoc(), resolve);
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_resolve_locale",
                             rt.i64(),
                             {canonicalizer, resolver, adaptor.getLocales()}));
    return success();
  }
};

struct IntlSupportedLocalesLowering : RtPattern<dyn::IntlSupportedLocalesOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlSupportedLocalesOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    const auto *service = intl_locale_service(op.getService());
    if (!service)
      return rw.notifyMatchFailure(op, "unknown Intl locale profile");
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto supports = rt.declare(rw, service->supports, rt.i32(), {rt.ptr()});
    Value canonicalizer =
        LLVM::AddressOfOp::create(rw, op.getLoc(), canonicalize);
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), supports);
    Value method = rt.bytesPtr(rw, op.getLoc(), service->method);
    rw.replaceOp(op, rt.call(rw, op.getLoc(),
                             "tsllvm_rt_intl_supported_locales", rt.i64(),
                             {canonicalizer, provider, method,
                              adaptor.getLocales(), adaptor.getOptions()}));
    return success();
  }
};

struct IntlNumberAtLocaleLowering : RtPattern<dyn::IntlNumberAtLocaleOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlNumberAtLocaleOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    bool parts = op.getParts();
    auto format =
        parts ? rt.declare(rw, "tsllvm_icu_number_parts_at_locale", rt.i32(),
                           {rt.ptr(), rt.ptr(), rw.getF64Type(), rt.ptr(),
                            rt.i32(), rt.ptr(), rt.ptr()})
              : rt.declare(rw, "tsllvm_icu_number_at_locale", rt.ptr(),
                           {rt.ptr(), rt.ptr(), rw.getF64Type(), rt.ptr(),
                            rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), format);
    auto skeleton = op.getSkeletonAttr();
    Value options =
        skeleton ? rt.bytesPtr(rw, op.getLoc(), skeleton.getValue())
                 : LLVM::ZeroOp::create(rw, op.getLoc(), rt.ptr()).getResult();
    rw.replaceOp(op, rt.call(rw, op.getLoc(),
                             parts ? "tsllvm_rt_intl_number_parts_at_locale"
                                   : "tsllvm_rt_intl_number_at_locale",
                             rt.i64(),
                             {provider, adaptor.getLocale(), options,
                              adaptor.getValue()}));
    return success();
  }
};

struct IntlCollatorEnUSLowering : RtPattern<dyn::IntlCollatorEnUSOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlCollatorEnUSOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto compare = rt.declare(
        rw, "tsllvm_icu_collator_en_us", rt.i32(),
        {rt.i32(), rt.ptr(), rt.ptr(), rt.i32(), rt.ptr(), rt.i32()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), compare);
    auto options = op.getOptionsAttr();
    Value flags = rt.constI32(rw, op.getLoc(), options ? options.getInt() : 0);
    auto collation = op.getCollationAttr();
    Value tailoring =
        collation ? rt.bytesPtr(rw, op.getLoc(), collation.getValue())
                  : LLVM::ZeroOp::create(rw, op.getLoc(), rt.ptr()).getResult();
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_collator_en_us",
                             rt.i64(),
                             {provider, flags, tailoring, adaptor.getLeft(),
                              adaptor.getRight()}));
    return success();
  }
};

struct IntlCollatorAtLocaleLowering : RtPattern<dyn::IntlCollatorAtLocaleOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlCollatorAtLocaleOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto compare =
        rt.declare(rw, "tsllvm_icu_collator_at_locale", rt.i32(),
                   {rt.ptr(), rt.ptr(), rt.i32(), rt.ptr(), rt.i32()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), compare);
    rw.replaceOp(op, rt.call(rw, op.getLoc(),
                             "tsllvm_rt_intl_collator_at_locale", rt.i64(),
                             {provider, adaptor.getLocale(), adaptor.getLeft(),
                              adaptor.getRight()}));
    return success();
  }
};

struct IntlCollatorOptionsLowering : RtPattern<dyn::IntlCollatorOptionsOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlCollatorOptionsOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto resolve =
        rt.declare(rw, "tsllvm_icu_resolve_collator_options", rt.ptr(),
                   {rt.ptr(), rt.i64(), rt.i32(), rt.ptr(), rt.ptr()});
    Value canonicalizer =
        LLVM::AddressOfOp::create(rw, op.getLoc(), canonicalize);
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), resolve);
    Value method =
        rt.bytesPtr(rw, op.getLoc(),
                    op.getLocaleCompare() ? "String.prototype.localeCompare"
                                          : "Intl.Collator");
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_collator_options",
                             rt.i64(),
                             {canonicalizer, provider, method,
                              adaptor.getLocales(), adaptor.getOptions()}));
    return success();
  }
};

struct IntlCollatorValueLowering : RtPattern<dyn::IntlCollatorValueOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlCollatorValueOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto resolve =
        rt.declare(rw, "tsllvm_icu_resolve_collator_options", rt.ptr(),
                   {rt.ptr(), rt.i64(), rt.i32(), rt.ptr(), rt.ptr()});
    auto compare =
        rt.declare(rw, "tsllvm_icu_collator_at_locale", rt.i32(),
                   {rt.ptr(), rt.ptr(), rt.i32(), rt.ptr(), rt.i32()});
    auto describe = rt.declare(rw, "tsllvm_icu_collator_describe", rt.i32(),
                               {rt.ptr(), rt.ptr()});
    auto supports = rt.declare(rw, "tsllvm_icu_collator_supports_locale",
                               rt.i32(), {rt.ptr()});
    SmallVector<Value> providers;
    for (auto function : {canonicalize, resolve, compare, describe, supports})
      providers.push_back(LLVM::AddressOfOp::create(rw, op.getLoc(), function));
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_collator_value",
                             rt.i64(), providers));
    return success();
  }
};

struct IntlLocaleCompareLookupLowering
    : RtPattern<dyn::IntlLocaleCompareLookupOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlLocaleCompareLookupOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.call(rw, op.getLoc(),
                             "tsllvm_rt_intl_locale_compare_lookup", rt.i64(),
                             {adaptor.getReceiver()}));
    return success();
  }
};

struct IntlLocaleCompareInvokeLowering
    : RtPattern<dyn::IntlLocaleCompareInvokeOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlLocaleCompareInvokeOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value args = rt.stackArgs(rw, op, adaptor.getArgs());
    if (!args)
      return rw.notifyMatchFailure(op, "expected a function body");
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto resolve =
        rt.declare(rw, "tsllvm_icu_resolve_collator_options", rt.ptr(),
                   {rt.ptr(), rt.i64(), rt.i32(), rt.ptr(), rt.ptr()});
    auto compare =
        rt.declare(rw, "tsllvm_icu_collator_at_locale", rt.i32(),
                   {rt.ptr(), rt.ptr(), rt.i32(), rt.ptr(), rt.i32()});
    Value canonicalizer = LLVM::AddressOfOp::create(rw, loc, canonicalize);
    Value resolver = LLVM::AddressOfOp::create(rw, loc, resolve);
    Value comparator = LLVM::AddressOfOp::create(rw, loc, compare);
    Value count = rt.constI64(rw, loc, adaptor.getArgs().size());
    SmallVector<Value> operands{
        canonicalizer,         resolver, comparator, adaptor.getCallee(),
        adaptor.getReceiver(), args,     count};
    appendRuntimeAttribute(rt, rw, loc, operands, op.getLabel());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_intl_locale_compare_invoke",
                             rt.i64(), operands));
    return success();
  }
};

struct IntlDatePrepareLowering : RtPattern<dyn::IntlDatePrepareOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlDatePrepareOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    auto prepare =
        rt.declare(rw, "tsllvm_icu_date_prime_default_zone", rt.i32(), {});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), prepare);
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_date_prepare",
                             rt.i64(), {provider}));
    return success();
  }
};

struct IntlDateAtLocaleLowering : RtPattern<dyn::IntlDateAtLocaleOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlDateAtLocaleOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto format = rt.declare(rw, "tsllvm_icu_date_at_locale", rt.ptr(),
                             {rt.ptr(), rw.getF64Type(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), format);
    rw.replaceOp(
        op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_date_at_locale", rt.i64(),
                    {provider, adaptor.getLocale(), adaptor.getValue()}));
    return success();
  }
};

struct IntlDateZoneLowering : RtPattern<dyn::IntlDateZoneOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlDateZoneOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto resolve = rt.declare(rw, "tsllvm_icu_resolve_date_zone", rt.i32(),
                              {rt.ptr(), rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), resolve);
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_date_zone",
                             rt.i64(), {provider, adaptor.getName()}));
    return success();
  }
};

struct IntlDateEnUSLowering : RtPattern<dyn::IntlDateEnUSOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlDateEnUSOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto formatted = [&](Value provider, Value pattern, const char *formatter,
                         const char *method) {
      Value zone = adaptor.getZone();
      Value utc = rt.constI32(rw, loc, op.getUtc());
      SmallVector<Value> operands{
          provider, pattern, utc,
          zone ? zone : rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED)),
          adaptor.getValue()};
      if (op.getDateReceiver()) {
        Value resolver = LLVM::ZeroOp::create(rw, loc, rt.ptr());
        if (zone) {
          auto resolve = rt.declare(rw, "tsllvm_icu_resolve_date_zone",
                                    rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
          resolver = LLVM::AddressOfOp::create(rw, loc, resolve);
        }
        operands.push_back(resolver);
      }
      rw.replaceOp(op,
                   rt.call(rw, loc, op.getDateReceiver() ? method : formatter,
                           rt.i64(), operands));
      return success();
    };
    if (auto styles = op.getStylesAttr()) {
      auto format =
          rt.declare(rw, "tsllvm_icu_date_with_styles_en_us", rt.ptr(),
                     {rt.i32(), rt.ptr(), rt.i32(), rw.getF64Type(), rt.ptr()});
      Value provider = LLVM::AddressOfOp::create(rw, loc, format);
      Value widths = rt.constI32(rw, loc, styles.getInt());
      return formatted(provider, widths,
                       "tsllvm_rt_intl_date_with_styles_en_us",
                       "tsllvm_rt_intl_date_method_with_styles_en_us");
    }
    if (auto skeleton = op.getSkeletonAttr()) {
      auto format =
          rt.declare(rw, "tsllvm_icu_date_with_skeleton_en_us", rt.ptr(),
                     {rt.ptr(), rt.ptr(), rt.i32(), rw.getF64Type(), rt.ptr()});
      Value provider = LLVM::AddressOfOp::create(rw, loc, format);
      Value fields = rt.bytesPtr(rw, loc, skeleton.getValue());
      return formatted(provider, fields,
                       "tsllvm_rt_intl_date_with_skeleton_en_us",
                       "tsllvm_rt_intl_date_method_with_skeleton_en_us");
    }
    if (op.getDateReceiver())
      return rw.notifyMatchFailure(op, "expected a Date receiver pattern");
    auto format = rt.declare(rw, "tsllvm_icu_date_en_us", rt.ptr(),
                             {rw.getF64Type(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), format);
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_date_en_us",
                             rt.i64(), {provider, adaptor.getValue()}));
    return success();
  }
};

struct IntlDateMethodEnUSLowering : RtPattern<dyn::IntlDateMethodEnUSOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlDateMethodEnUSOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto format = rt.declare(rw, "tsllvm_icu_date_method_en_us", rt.ptr(),
                             {rw.getF64Type(), rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), format);
    Value mode = rt.constI32(rw, op.getLoc(), op.getMode());
    rw.replaceOp(op,
                 rt.call(rw, op.getLoc(), "tsllvm_rt_intl_date_method_en_us",
                         rt.i64(), {provider, adaptor.getReceiver(), mode}));
    return success();
  }
};

struct IntlDateMethodAtLocaleLowering
    : RtPattern<dyn::IntlDateMethodAtLocaleOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlDateMethodAtLocaleOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto resolve = rt.declare(rw, "tsllvm_icu_resolve_date_locale", rt.ptr(),
                              {rt.ptr(), rt.i64()});
    auto format = rt.declare(rw, "tsllvm_icu_date_method_at_locale", rt.ptr(),
                             {rt.ptr(), rw.getF64Type(), rt.i32(), rt.ptr()});
    Value canonicalizer =
        LLVM::AddressOfOp::create(rw, op.getLoc(), canonicalize);
    Value resolver = LLVM::AddressOfOp::create(rw, op.getLoc(), resolve);
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), format);
    Value mode = rt.constI32(rw, op.getLoc(), op.getMode());
    rw.replaceOp(op,
                 rt.call(rw, op.getLoc(),
                         "tsllvm_rt_intl_date_method_at_locale", rt.i64(),
                         {canonicalizer, resolver, provider,
                          adaptor.getReceiver(), adaptor.getLocales(), mode}));
    return success();
  }
};

struct IntlPluralEnUSLowering : RtPattern<dyn::IntlPluralEnUSOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlPluralEnUSOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto select = rt.declare(rw, "tsllvm_icu_plural_en_us", rt.i32(),
                             {rt.ptr(), rt.i32(), rw.getF64Type(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), select);
    auto skeleton = op.getSkeletonAttr();
    Value digits = rt.bytesPtr(rw, op.getLoc(),
                               skeleton ? skeleton.getValue()
                                        : ".### rounding-mode-half-up");
    Value ordinal = rt.constI32(rw, op.getLoc(), op.getOrdinal());
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_plural_en_us",
                             rt.i64(),
                             {provider, digits, ordinal, adaptor.getValue()}));
    return success();
  }
};

struct IntlRelativeEnUSLowering : RtPattern<dyn::IntlRelativeEnUSOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlRelativeEnUSOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    bool parts = op.getParts();
    auto format =
        parts ? rt.declare(
                    rw, "tsllvm_icu_relative_parts_en_us", rt.i32(),
                    {rw.getF64Type(), rt.i32(), rt.i32(), rt.ptr(), rt.ptr()})
              : rt.declare(rw, "tsllvm_icu_relative_en_us", rt.ptr(),
                           {rw.getF64Type(), rt.i32(), rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, loc, format);
    auto options = op.getOptionsAttr();
    Value flags = rt.constI32(rw, loc, options ? options.getInt() : 0);
    rw.replaceOp(
        op, rt.call(rw, loc,
                    parts ? "tsllvm_rt_intl_relative_parts_en_us"
                          : "tsllvm_rt_intl_relative_en_us",
                    rt.i64(),
                    {provider, flags, adaptor.getValue(), adaptor.getUnit()}));
    return success();
  }
};

struct IntlLocaleToStringLowering : RtPattern<dyn::IntlLocaleToStringOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlLocaleToStringOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto locale = rt.declare(rw, "tsllvm_icu_locale_canonicalize", rt.i32(),
                             {rt.ptr(), rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), locale);
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_locale_to_string",
                             rt.i64(), {provider, adaptor.getTag()}));
    return success();
  }
};

struct IntlLocaleTransformLowering : RtPattern<dyn::IntlLocaleTransformOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlLocaleTransformOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto transform = rt.declare(rw, "tsllvm_icu_locale_transform", rt.ptr(),
                                {rt.ptr(), rt.i32()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), transform);
    Value maximize = rt.constI32(rw, op.getLoc(), op.getMaximize());
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_locale_transform",
                             rt.i64(), {provider, adaptor.getTag(), maximize}));
    return success();
  }
};

struct IntlLocalePropertyLowering : RtPattern<dyn::IntlLocalePropertyOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlLocalePropertyOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto inspect = rt.declare(rw, "tsllvm_icu_locale_property", rt.i32(),
                              {rt.ptr(), rt.i32(), rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), inspect);
    Value property = rt.constI32(rw, op.getLoc(), op.getProperty());
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_locale_property",
                             rt.i64(), {provider, adaptor.getTag(), property}));
    return success();
  }
};

struct IntlSegmentOptionsLowering : RtPattern<dyn::IntlSegmentOptionsOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlSegmentOptionsOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_segment_options",
                             rt.i64(), {adaptor.getOptions()}));
    return success();
  }
};

struct IntlToStringLowering : RtPattern<dyn::IntlToStringOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlToStringOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_to_string",
                             rt.i64(), {adaptor.getInput()}));
    return success();
  }
};

struct IntlSegmentContainingLowering
    : RtPattern<dyn::IntlSegmentContainingEnUSOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlSegmentContainingEnUSOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto segment =
        rt.declare(rw, "tsllvm_icu_segment_containing_en_us", rt.i32(),
                   {rt.i32(), rt.ptr(), rt.i32(), rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), segment);
    rw.replaceOp(op,
                 rt.call(rw, op.getLoc(),
                         "tsllvm_rt_intl_segment_containing_en_us", rt.i64(),
                         {provider, adaptor.getGranularity(), adaptor.getText(),
                          adaptor.getIndex()}));
    return success();
  }
};

struct IntlListOptionsLowering : RtPattern<dyn::IntlListOptionsOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlListOptionsOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_list_options",
                             rt.i64(), {adaptor.getOptions()}));
    return success();
  }
};

struct IntlListEnUSLowering : RtPattern<dyn::IntlListEnUSOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlListEnUSOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    if (op.getParts()) {
      auto format =
          rt.declare(rw, "tsllvm_icu_list_parts_en_us", rt.i32(),
                     {rt.ptr(), rt.i32(), rt.i32(), rt.ptr(), rt.ptr()});
      Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), format);
      rw.replaceOp(
          op,
          rt.call(rw, op.getLoc(), "tsllvm_rt_intl_list_parts_en_us", rt.i64(),
                  {provider, adaptor.getOptions(), adaptor.getIterable()}));
      return success();
    }
    auto format = rt.declare(rw, "tsllvm_icu_list_en_us", rt.ptr(),
                             {rt.ptr(), rt.i32(), rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), format);
    rw.replaceOp(
        op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_list_en_us", rt.i64(),
                    {provider, adaptor.getOptions(), adaptor.getIterable()}));
    return success();
  }
};

struct IntlDisplayOptionsLowering : RtPattern<dyn::IntlDisplayOptionsOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlDisplayOptionsOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_display_options",
                             rt.i64(), {adaptor.getOptions()}));
    return success();
  }
};

struct IntlDisplayNameEnUSLowering : RtPattern<dyn::IntlDisplayNameEnUSOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlDisplayNameEnUSOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto lookup =
        rt.declare(rw, "tsllvm_icu_display_name_en_us", rt.i32(),
                   {rt.i32(), rt.ptr(), rt.i32(), rt.ptr(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, op.getLoc(), lookup);
    rw.replaceOp(op,
                 rt.call(rw, op.getLoc(), "tsllvm_rt_intl_display_name_en_us",
                         rt.i64(),
                         {provider, adaptor.getOptions(), adaptor.getCode()}));
    return success();
  }
};
