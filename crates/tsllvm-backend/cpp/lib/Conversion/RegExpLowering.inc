struct RegExpNewLowering : RtPattern<dyn::RegExpNewOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::RegExpNewOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value entry =
        LLVM::AddressOfOp::create(rw, loc, rt.ptr(), op.getEntryAttr());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_regexp_new", rt.i64(),
                             {entry, rt.bytesPtr(rw, loc, op.getSource()),
                              rt.constI64(rw, loc, op.getSource().size()),
                              rt.constI64(rw, loc, op.getFlags()),
                              rt.constI64(rw, loc, op.getRegisters()),
                              rt.constI64(rw, loc, op.getCaptures()),
                              rt.constI64(rw, loc, op.getStates()),
                              rt.bytesPtr(rw, loc, op.getNames())}));
    return success();
  }
};

struct RegExpStepLowering : RtPattern<dyn::RegExpStepOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::RegExpStepOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    static constexpr llvm::StringLiteral actions[] = {
        "get",   "set",    "push",      "pop",   "depth", "truncate",
        "clear", "assert", "reference", "visit", "read",
    };
    if (!llvm::is_contained(actions, op.getAction()))
      return op.emitOpError("unknown RegExp matcher action");
    std::string entry = ("tsllvm_rt_regexp_" + Twine(op.getAction())).str();
    rw.replaceOp(op,
                 rt.call(rw, op.getLoc(), entry, rt.i64(),
                         {adaptor.getState(), adaptor.getA(), adaptor.getB()}));
    return success();
  }
};

struct RegExpCharacterLowering : RtPattern<dyn::RegExpCharacterOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::RegExpCharacterOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    StringRef ranges = op.getRanges();
    if (ranges.size() % 8 != 0)
      return op.emitOpError("expected little-endian pairs of 32-bit bounds");
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_regexp_character", rt.i64(),
                             {adaptor.getState(), rt.bytesPtr(rw, loc, ranges),
                              rt.constI64(rw, loc, ranges.size() / 8),
                              rt.constI64(rw, loc, op.getMode())}));
    return success();
  }
};

struct RegExpDynamicLowering : RtPattern<dyn::RegExpDynamicOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::RegExpDynamicOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    auto compiler = rt.declare(
        rw, "tsllvm_regexp_compile_v1", rt.i32(),
        {rt.ptr(), rt.i64(), rw.getI8Type(), rt.ptr(), rt.i64(), rt.ptr()});
    Value entry = LLVM::AddressOfOp::create(rw, loc, compiler);
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_regexp_dynamic", rt.i64(),
                             {entry, adaptor.getPattern(), adaptor.getFlags(),
                              rt.constI64(rw, loc, op.getConstruct())}));
    return success();
  }
};

static void addRegExpLowering(RewritePatternSet &patterns,
                              const TypeConverter &converter, MLIRContext *ctx,
                              Runtime &rt) {
  patterns.add<RegExpNewLowering, RegExpStepLowering, RegExpCharacterLowering,
               RegExpDynamicLowering>(converter, ctx, rt);
}
