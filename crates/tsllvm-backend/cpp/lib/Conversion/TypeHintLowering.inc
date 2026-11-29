struct TypeHintLowering : RtPattern<dyn::TypeHintOp> {
  using RtPattern<dyn::TypeHintOp>::RtPattern;
  LogicalResult matchAndRewrite(dyn::TypeHintOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, adaptor.getValue());
    return success();
  }
};

/// Keep the generic operation on guard failure, with the original boxed values
/// in evaluation order. The tag predicate matches the runtime's is_num.
void lowerHintedSub(dyn::BinaryOp op, Value lhs, Value rhs, StringRef generic,
                    Runtime &rt, ConversionPatternRewriter &rw) {
  Location loc = op.getLoc();
  Block *entry = op->getBlock();
  Block *join = rw.splitBlock(entry, op->getIterator());
  Block *fast = rw.createBlock(join);
  Block *slow = rw.createBlock(join);
  BlockArgument result = join->addArgument(rt.i64(), loc);

  rw.setInsertionPointToEnd(entry);
  uint64_t offset = rt.useJscEncoding ? TSV_JSC_DOUBLE_OFFSET : 0;
  Value boundary = rt.constI64(
      rw, loc, rt.useJscEncoding ? offset : TSV_NANBOX_SMALL_BIGINT);
  auto predicate =
      rt.useJscEncoding ? LLVM::ICmpPredicate::uge : LLVM::ICmpPredicate::ult;
  Value leftNum = LLVM::ICmpOp::create(rw, loc, predicate, lhs, boundary);
  Value rightNum = LLVM::ICmpOp::create(rw, loc, predicate, rhs, boundary);
  Value both = LLVM::AndOp::create(rw, loc, leftNum, rightNum);
  LLVM::CondBrOp::create(rw, loc, both, fast, slow);

  rw.setInsertionPointToEnd(fast);
  Value doubleOffset;
  if (offset)
    doubleOffset = rt.constI64(rw, loc, offset);
  auto unbox = [&](Value boxed) -> Value {
    if (offset)
      boxed = LLVM::SubOp::create(rw, loc, boxed, doubleOffset);
    return LLVM::BitcastOp::create(rw, loc, rw.getF64Type(), boxed);
  };
  Value left = unbox(lhs);
  Value right = unbox(rhs);
  Value difference = LLVM::FSubOp::create(rw, loc, left, right);
  Value isNan = LLVM::FCmpOp::create(rw, loc, LLVM::FCmpPredicate::uno,
                                     difference, difference);
  Value raw = LLVM::BitcastOp::create(rw, loc, rt.i64(), difference);
  Value nan = rt.constI64(rw, loc, TSV_CANONICAL_NAN);
  Value boxed = LLVM::SelectOp::create(rw, loc, isNan, nan, raw);
  if (offset)
    boxed = LLVM::AddOp::create(rw, loc, boxed, doubleOffset);
  LLVM::BrOp::create(rw, loc, ValueRange{boxed}, join);

  rw.setInsertionPointToEnd(slow);
  Value fallback = rt.call(rw, loc, generic, rt.i64(), {lhs, rhs});
  LLVM::BrOp::create(rw, loc, ValueRange{fallback}, join);
  rw.replaceOp(op, result);
}
