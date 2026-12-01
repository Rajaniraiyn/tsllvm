struct IntlSegmenterValueLowering : RtPattern<dyn::IntlSegmenterValueOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlSegmenterValueOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto resolve = rt.declare(rw, "tsllvm_icu_resolve_segmenter_locale",
                              rt.ptr(), {rt.ptr(), rt.i64()});
    auto find = rt.declare(
        rw, "tsllvm_icu_segment_containing", rt.i32(),
        {rt.ptr(), rt.i32(), rt.ptr(), rt.i32(), rt.i32(), rt.ptr()});
    auto supports = rt.declare(rw, "tsllvm_icu_segmenter_supports_locale",
                               rt.i32(), {rt.ptr()});
    auto open = rt.declare(rw, "tsllvm_icu_segment_iterator_open", rt.ptr(),
                           {rt.ptr(), rt.i32(), rt.ptr(), rt.i32()});
    auto next = rt.declare(rw, "tsllvm_icu_segment_iterator_next", rt.i32(),
                           {rt.ptr(), rt.i32(), rt.ptr()});
    auto close = rt.declare(rw, "tsllvm_icu_segment_iterator_close",
                            rt.voidTy(), {rt.ptr()});
    SmallVector<Value> providers;
    for (auto provider :
         {canonicalize, resolve, find, supports, open, next, close})
      providers.push_back(LLVM::AddressOfOp::create(rw, loc, provider));
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_intl_segmenter_value",
                             rt.i64(), providers));
    return success();
  }
};

struct IntlSegmentConfigureLowering : RtPattern<dyn::IntlSegmentConfigureOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlSegmentConfigureOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value undefined = rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED));
    Value granularitySlot = rt.stackArgs(rw, op, ValueRange{undefined});
    if (!granularitySlot)
      return rw.notifyMatchFailure(op, "expected a function body");
    auto canonicalize = rt.declare(rw, "tsllvm_icu_locale_canonicalize",
                                   rt.i32(), {rt.ptr(), rt.i32(), rt.ptr()});
    auto resolve = rt.declare(rw, "tsllvm_icu_resolve_segmenter_locale",
                              rt.ptr(), {rt.ptr(), rt.i64()});
    Value canonicalizer = LLVM::AddressOfOp::create(rw, loc, canonicalize);
    Value resolver = LLVM::AddressOfOp::create(rw, loc, resolve);
    Value locale =
        rt.call(rw, loc, "tsllvm_rt_intl_segment_configure", rt.i64(),
                {canonicalizer, resolver, adaptor.getLocales(),
                 adaptor.getOptions(), granularitySlot});
    Value granularity =
        LLVM::LoadOp::create(rw, loc, rt.i64(), granularitySlot);
    rw.replaceOp(op, {locale, granularity});
    return success();
  }
};

struct IntlSegmentAtLocaleLowering : RtPattern<dyn::IntlSegmentContainingOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::IntlSegmentContainingOp op,
                                OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto find = rt.declare(
        rw, "tsllvm_icu_segment_containing", rt.i32(),
        {rt.ptr(), rt.i32(), rt.ptr(), rt.i32(), rt.i32(), rt.ptr()});
    Value provider = LLVM::AddressOfOp::create(rw, loc, find);
    rw.replaceOp(
        op, rt.call(rw, loc, "tsllvm_rt_intl_segment_containing", rt.i64(),
                    {provider, adaptor.getLocale(), adaptor.getGranularity(),
                     adaptor.getInput(), adaptor.getIndex()}));
    return success();
  }
};
