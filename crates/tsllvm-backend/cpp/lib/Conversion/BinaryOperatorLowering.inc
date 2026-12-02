static bool hasStringEntry(BinaryKind kind) {
  switch (kind) {
  case BinaryKind::Add:
  case BinaryKind::Lt:
  case BinaryKind::Le:
  case BinaryKind::Gt:
  case BinaryKind::Ge:
    return true;
  default:
    return false;
  }
}

namespace {

struct BinaryLowering : RtPattern<dyn::BinaryOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::BinaryOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto kind = op.getKind();
    std::string fn =
        ("tsllvm_rt_binary_" + dyn::stringifyBinaryKind(kind)).str();
    // The entry still checks the pair. The other operand can require ordered
    // coercion, produce an abrupt completion, or select numeric comparison.
    if (hasStringEntry(kind) && rt.hasStringOperand(op))
      fn += "_string";
    if (rt.options.wideBitwise && numberBitwise(kind))
      fn += "_wide";
    rw.replaceOp(op, rt.call(rw, op.getLoc(), fn, rt.i64(),
                             {adaptor.getLhs(), adaptor.getRhs()}));
    return success();
  }
};

} // namespace

void populateBinaryOperatorPatterns(const TypeConverter &converter,
                                    RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<BinaryLowering>(converter, patterns.getContext(), rt);
}
