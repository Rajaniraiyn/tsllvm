void weightColdBranches(ModuleOp module, bool exceptions, bool guards) {
  if (!exceptions && !guards)
    return;
  auto exceptional = exceptionWeights(module.getContext());
  auto guarded = DenseI32ArrayAttr::get(module.getContext(), {2000, 1});
  module.walk([&](cf::CondBranchOp branch) {
    if (branch.getBranchWeightsAttr())
      return;
    Operation *condition = branch.getCondition().getDefiningOp();
    if (exceptions && isa_and_nonnull<dyn::IsExceptionOp>(condition))
      branch.setBranchWeightsAttr(exceptional);
    else if (guards &&
             isa_and_nonnull<dyn::IntrinsicPristineOp, dyn::NumberPairOp>(
                 condition))
      branch.setBranchWeightsAttr(guarded);
  });
}

namespace {

struct TypeHintLowering : RtPattern<dyn::TypeHintOp> {
  using RtPattern<dyn::TypeHintOp>::RtPattern;
  LogicalResult matchAndRewrite(dyn::TypeHintOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, adaptor.getValue());
    return success();
  }
};

struct NumberPairLowering : RtPattern<dyn::NumberPairOp> {
  using RtPattern<dyn::NumberPairOp>::rt;
  using RtPattern<dyn::NumberPairOp>::RtPattern;

  LogicalResult matchAndRewrite(dyn::NumberPairOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value lhs = adaptor.getLhs(), rhs = adaptor.getRhs();
    bool lhsKnown = rt.numberOperand(op, 0);
    bool rhsKnown = rt.numberOperand(op, 1);
    if (lhsKnown && rhsKnown) {
      rw.replaceOpWithNewOp<LLVM::ConstantOp>(op, rw.getI1Type(),
                                              rw.getBoolAttr(true));
      return success();
    }
    Value boundary =
        rt.constI64(rw, loc,
                    rt.options.useJscEncoding ? TSV_JSC_DOUBLE_OFFSET
                                              : TSV_NANBOX_FIRST_TAG);
    auto predicate = rt.options.useJscEncoding ? LLVM::ICmpPredicate::uge
                                               : LLVM::ICmpPredicate::ult;
    auto isNumber = [&](Value value) {
      return LLVM::ICmpOp::create(rw, loc, predicate, value, boundary)
          .getResult();
    };
    if (lhsKnown)
      rw.replaceOp(op, isNumber(rhs));
    else if (rhsKnown)
      rw.replaceOp(op, isNumber(lhs));
    else {
      Value leftNum = isNumber(lhs);
      Value rightNum = isNumber(rhs);
      rw.replaceOpWithNewOp<LLVM::AndOp>(op, leftNum, rightNum);
    }
    return success();
  }
};

struct NumberSubLowering : RtPattern<dyn::NumberSubOp> {
  using RtPattern<dyn::NumberSubOp>::rt;
  using RtPattern<dyn::NumberSubOp>::RtPattern;

  LogicalResult matchAndRewrite(dyn::NumberSubOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value lhs = decodeNumber(rw, loc, adaptor.getLhs(), rt);
    Value rhs = decodeNumber(rw, loc, adaptor.getRhs(), rt);
    Value result = LLVM::FSubOp::create(rw, loc, lhs, rhs);
    rw.replaceOp(op, encodeNumber(rw, loc, result, /*nonNaN=*/false, rt));
    return success();
  }
};

} // namespace

void populateGuardPatterns(const TypeConverter &converter,
                           RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<TypeHintLowering, NumberPairLowering, NumberSubLowering>(
      converter, patterns.getContext(), rt);
}
