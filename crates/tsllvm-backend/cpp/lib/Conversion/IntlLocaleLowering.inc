struct IntlSupportedValuesLowering : RtPattern<dyn::IntlSupportedValuesOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlSupportedValuesOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_supported_values",
                             rt.i64(), {adaptor.getKey()}));
    return success();
  }
};

struct IntlSupportedValuesValueLowering
    : RtPattern<dyn::IntlSupportedValuesValueOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlSupportedValuesValueOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.call(rw, op.getLoc(),
                             "tsllvm_rt_intl_supported_values_value", rt.i64(),
                             {}));
    return success();
  }
};

struct IntlLocaleValueLowering : RtPattern<dyn::IntlLocaleValueOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlLocaleValueOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto open =
        rt.declare(rw, "tsllvm_icu_locale_builder_open", rt.ptr(), {rt.ptr()});
    auto set = rt.declare(rw, "tsllvm_icu_locale_builder_set", rt.i32(),
                          {rt.ptr(), rt.i32(), rt.ptr()});
    auto finish = rt.declare(rw, "tsllvm_icu_locale_builder_finish", rt.ptr(),
                             {rt.ptr()});
    auto close = rt.declare(rw, "tsllvm_icu_locale_builder_close", rt.voidTy(),
                            {rt.ptr()});
    auto inspect = rt.declare(rw, "tsllvm_icu_locale_property", rt.i32(),
                              {rt.ptr(), rt.i32(), rt.i32(), rt.ptr()});
    auto transform = rt.declare(rw, "tsllvm_icu_locale_transform", rt.ptr(),
                                {rt.ptr(), rt.i32()});
    auto direction = rt.declare(rw, "tsllvm_icu_locale_text_direction",
                                rt.i32(), {rt.ptr()});
    auto week = rt.declare(rw, "tsllvm_icu_locale_week", rt.i32(),
                           {rt.ptr(), rt.ptr()});
    auto values = rt.declare(rw, "tsllvm_icu_locale_values", rt.i32(),
                             {rt.ptr(), rt.i32(), rt.i32(), rt.ptr()});
    SmallVector<Value> providers;
    for (auto entry : {canonicalize, open, set, finish, close, inspect,
                       transform, direction, week, values})
      providers.push_back(LLVM::AddressOfOp::create(rw, op.getLoc(), entry));
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_intl_locale_value",
                             rt.i64(), providers));
    return success();
  }
};

struct IntlLocaleValuesLowering : RtPattern<dyn::IntlLocaleValuesOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlLocaleValuesOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto values = rt.declare(rw, "tsllvm_icu_locale_values", rt.i32(),
                             {rt.ptr(), rt.i32(), rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, loc, values);
    Value query = rt.constI32(rw, loc, op.getQuery());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_intl_locale_values", rt.i64(),
                             {provider, adaptor.getLocale(), query}));
    return success();
  }
};

struct IntlLocaleConfigureLowering : RtPattern<dyn::IntlLocaleConfigureOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlLocaleConfigureOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto open =
        rt.declare(rw, "tsllvm_icu_locale_builder_open", rt.ptr(), {rt.ptr()});
    auto set = rt.declare(rw, "tsllvm_icu_locale_builder_set", rt.i32(),
                          {rt.ptr(), rt.i32(), rt.ptr()});
    auto finish = rt.declare(rw, "tsllvm_icu_locale_builder_finish", rt.ptr(),
                             {rt.ptr()});
    auto close = rt.declare(rw, "tsllvm_icu_locale_builder_close", rt.voidTy(),
                            {rt.ptr()});
    SmallVector<Value> operands;
    for (auto provider : {canonicalize, open, set, finish, close})
      operands.push_back(LLVM::AddressOfOp::create(rw, loc, provider));
    operands.push_back(adaptor.getTag());
    operands.push_back(adaptor.getOptions());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_intl_locale_configure",
                             rt.i64(), operands));
    return success();
  }
};

struct IntlLocaleInfoLowering : RtPattern<dyn::IntlLocaleInfoOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlLocaleInfoOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    bool week = op.getWeek();
    auto provider = week ? rt.declare(rw, "tsllvm_icu_locale_week", rt.i32(),
                                      {rt.ptr(), rt.ptr()})
                         : rt.declare(rw, "tsllvm_icu_locale_text_direction",
                                      rt.i32(), {rt.ptr()});
    Value entry = LLVM::AddressOfOp::create(rw, loc, provider);
    rw.replaceOp(op, rt.call(rw, loc,
                             week ? "tsllvm_rt_intl_locale_week_info"
                                  : "tsllvm_rt_intl_locale_text_info",
                             rt.i64(), {entry, adaptor.getLocale()}));
    return success();
  }
};
