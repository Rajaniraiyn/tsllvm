namespace {

struct ProcessEntryLowering : RtPattern<dyn::ProcessEntryOp> {
  using RtPattern::RtPattern;

  LogicalResult
  matchAndRewrite(dyn::ProcessEntryOp op, OpAdaptor adaptor,
                  ConversionPatternRewriter &rewriter) const override {
    rt.call(rewriter, op.getLoc(), "tsllvm_rt_process_entry", rt.voidTy(),
            {adaptor.getEntry()});
    rewriter.eraseOp(op);
    return success();
  }
};

} // namespace

void populateProcessPatterns(const TypeConverter &converter,
                             RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<ProcessEntryLowering>(converter, patterns.getContext(), rt);
}
