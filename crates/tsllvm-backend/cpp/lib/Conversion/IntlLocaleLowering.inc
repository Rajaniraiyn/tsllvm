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
