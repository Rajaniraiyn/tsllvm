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

void countGuardMisses(Runtime &rt, unsigned limit) {
  if (!limit)
    return;
  ModuleOp module = rt.module;
  MLIRContext *ctx = module.getContext();
  SmallVector<cf::CondBranchOp> guards;
  module.walk([&](cf::CondBranchOp branch) {
    auto pair = branch.getCondition().getDefiningOp<dyn::NumberPairOp>();
    if (pair && !(rt.numberOperand(pair, 0) && rt.numberOperand(pair, 1)))
      guards.push_back(branch);
  });
  auto i8 = IntegerType::get(ctx, 8);
  auto saturation = static_cast<int8_t>(std::min(limit, 127u));
  unsigned site = 0;
  for (cf::CondBranchOp branch : guards) {
    Location loc = branch.getLoc();
    OpBuilder top = OpBuilder::atBlockBegin(module.getBody());
    auto counter = LLVM::GlobalOp::create(
        top, loc, i8, /*isConstant=*/false, LLVM::Linkage::Private,
        ("tsjs.guard_misses." + Twine(site++)).str(), top.getI8IntegerAttr(0),
        /*alignment=*/1);

    // Hit path: the guard holds only while this site has missed fewer than
    // `limit` times. After that the site always takes the generic path.
    OpBuilder b(branch);
    Value bound =
        LLVM::ConstantOp::create(b, loc, i8, b.getI8IntegerAttr(saturation));
    Value count = LLVM::LoadOp::create(
        b, loc, i8, LLVM::AddressOfOp::create(b, loc, counter));
    Value live =
        LLVM::ICmpOp::create(b, loc, LLVM::ICmpPredicate::ult, count, bound);
    Value condition = LLVM::AndOp::create(b, loc, branch.getCondition(), live);
    branch.getConditionMutable().set(condition);

    // Miss path: count the miss on a new block on the false edge, saturating
    // at `limit`.
    Block *generic = branch.getFalseDest();
    SmallVector<Value> operands(branch.getFalseDestOperands());
    auto *miss = new Block();
    generic->getParent()->getBlocks().insert(generic->getIterator(), miss);
    OpBuilder m = OpBuilder::atBlockEnd(miss);
    Value address = LLVM::AddressOfOp::create(m, loc, counter);
    Value seen = LLVM::LoadOp::create(m, loc, i8, address);
    Value one = LLVM::ConstantOp::create(m, loc, i8, m.getI8IntegerAttr(1));
    Value below =
        LLVM::ICmpOp::create(m, loc, LLVM::ICmpPredicate::ult, seen, bound);
    Value next = LLVM::SelectOp::create(
        m, loc, below, LLVM::AddOp::create(m, loc, seen, one), seen);
    LLVM::StoreOp::create(m, loc, next, address);
    cf::BranchOp::create(m, loc, generic, operands);
    branch.getFalseDestOperandsMutable().clear();
    branch->setSuccessor(miss, 1);
  }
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
