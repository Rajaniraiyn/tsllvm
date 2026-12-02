// Thrown errors, pending exceptions and uncaught reports.

namespace {

struct ThrowErrorLowering : RtPattern<dyn::ThrowErrorOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::ThrowErrorOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    StringRef kindName = dyn::stringifyErrorKind(op.getKind());
    Value kind = rt.bytesPtr(rw, loc, kindName);
    Value klen = rt.constI64(rw, loc, kindName.size());
    Value msg = rt.bytesPtr(rw, loc, op.getMessage());
    Value mlen = rt.constI64(rw, loc, op.getMessage().size());
    rt.call(rw, loc, "tsllvm_rt_throw_error", rt.voidTy(),
            {kind, klen, msg, mlen});
    rw.eraseOp(op);
    return success();
  }
};

struct RaiseLowering : RtPattern<dyn::RaiseOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::RaiseOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rt.call(rw, op.getLoc(), "tsllvm_rt_raise", rt.voidTy(),
            {adaptor.getValue()});
    rw.eraseOp(op);
    return success();
  }
};

struct TakeExceptionLowering : RtPattern<dyn::TakeExceptionOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::TakeExceptionOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(
        op, rt.call(rw, op.getLoc(), "tsllvm_rt_take_exception", rt.i64(), {}));
    return success();
  }
};

struct IsExceptionLowering : RtPattern<dyn::IsExceptionOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::IsExceptionOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value token = rt.constI64(rw, loc, rt.immediate(TSV_IMM_EXCEPTION));
    rw.replaceOp(op, LLVM::ICmpOp::create(rw, loc, LLVM::ICmpPredicate::eq,
                                          adaptor.getValue(), token));
    return success();
  }
};

struct ReturnExceptionLowering : RtPattern<dyn::ReturnExceptionOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::ReturnExceptionOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    Value token = rt.constI64(rw, op.getLoc(), rt.immediate(TSV_IMM_EXCEPTION));
    rw.replaceOpWithNewOp<LLVM::ReturnOp>(op, ValueRange{token});
    return success();
  }
};

struct ReportExceptionLowering : RtPattern<dyn::ReportExceptionOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::ReportExceptionOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    auto name = op.getEsmStartup() ? "tsllvm_rt_report_esm_exception"
                                   : "tsllvm_rt_report_exception";
    auto report = rt.declare(rw, name, rt.voidTy(), {});
    report.setNoreturnAttr(rw.getUnitAttr());
    report.setColdAttr(rw.getUnitAttr());
    LLVM::CallOp::create(rw, op.getLoc(), report, ValueRange{});
    rw.replaceOpWithNewOp<LLVM::UnreachableOp>(op);
    return success();
  }
};

} // namespace

void populateExceptionPatterns(const TypeConverter &converter,
                               RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<ThrowErrorLowering, RaiseLowering, TakeExceptionLowering,
               ReturnExceptionLowering, IsExceptionLowering,
               ReportExceptionLowering>(converter, patterns.getContext(), rt);
}
