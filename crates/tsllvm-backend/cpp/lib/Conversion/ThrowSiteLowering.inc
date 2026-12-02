namespace {

struct RaiseAtLowering : RtPattern<dyn::RaiseAtOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::RaiseAtOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    StringRef excerpt = op.getExcerpt();
    if (excerpt.size() > UINT32_MAX)
      return op.emitOpError("source excerpt is too long");
    std::string row(TSLLVM_THROW_EXCERPT, '\0');
    auto *fields = reinterpret_cast<uint8_t *>(row.data());
    tsllvm_source_write_u32(fields + TSLLVM_THROW_EXCERPT_LENGTH,
                            excerpt.size());
    row.append(excerpt.data(), excerpt.size());
    Value site = rt.bytesPtr(rw, loc, row);
    rt.call(rw, loc, "tsllvm_rt_raise_at", rt.voidTy(),
            {adaptor.getValue(), site});
    rw.eraseOp(op);
    return success();
  }
};

struct ExceptionSiteLowering : RtPattern<dyn::ExceptionSiteOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::ExceptionSiteOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(
        op, rt.call(rw, op.getLoc(), "tsllvm_rt_exception_site", rt.i64(), {}));
    return success();
  }
};

struct ResumeRaiseLowering : RtPattern<dyn::ResumeRaiseOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::ResumeRaiseOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rt.call(rw, op.getLoc(), "tsllvm_rt_resume_raise", rt.voidTy(),
            {adaptor.getValue(), adaptor.getSite()});
    rw.eraseOp(op);
    return success();
  }
};

} // namespace

void populateThrowSitePatterns(const TypeConverter &converter,
                               RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<RaiseAtLowering, ExceptionSiteLowering, ResumeRaiseLowering>(
      converter, patterns.getContext(), rt);
}
