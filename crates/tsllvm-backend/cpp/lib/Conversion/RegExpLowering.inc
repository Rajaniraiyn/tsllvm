namespace {

struct RegExpNewLowering : RtPattern<dyn::RegExpNewOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::RegExpNewOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value entry =
        LLVM::AddressOfOp::create(rw, loc, rt.ptr(), op.getEntryAttr());
    Value startUnits =
        op.getStartUnits().empty()
            ? LLVM::ZeroOp::create(rw, loc, rt.ptr()).getResult()
            : rt.bytesPtr(rw, loc, op.getStartUnits());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_regexp_new",
                             {entry, rt.bytesPtr(rw, loc, op.getSource()),
                              rt.constI64(rw, loc, op.getSource().size()),
                              rt.constI64(rw, loc, op.getFlags()),
                              rt.constI64(rw, loc, op.getRegisters()),
                              rt.constI64(rw, loc, op.getCaptures()),
                              rt.constI64(rw, loc, op.getStates()),
                              rt.bytesPtr(rw, loc, op.getNames()),
                              startUnits}));
    return success();
  }
};

struct RegExpStepLowering : RtPattern<dyn::RegExpStepOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::RegExpStepOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    llvm::StringSwitch<StringRef> action(op.getAction());
#define REGEXP_STEP(name) action.Case(#name, "tsllvm_rt_regexp_" #name);
#include "tsllvm_regexp_helpers.def"
    StringRef entry = action.Default(StringRef());
    if (entry.empty())
      return op.emitOpError("unknown RegExp matcher action");
    rw.replaceOp(op,
                 rt.call(rw, op.getLoc(), entry,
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
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_regexp_character",
                             {adaptor.getState(), rt.bytesPtr(rw, loc, ranges),
                              rt.constI64(rw, loc, ranges.size() / 8),
                              rt.constI64(rw, loc, op.getMode())}));
    return success();
  }
};

struct RegExpRequireLowering : RtPattern<dyn::RegExpRequireOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::RegExpRequireOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    // The driver uses the marker for target diagnostics. The runtime
    // constructor has an ordinary static reference to the pattern compiler.
    rw.eraseOp(op);
    return success();
  }
};

} // namespace

void populateRegExpPatterns(const TypeConverter &converter,
                            RewritePatternSet &patterns, Runtime &rt) {
  MLIRContext *ctx = patterns.getContext();
  patterns.add<RegExpNewLowering, RegExpStepLowering, RegExpCharacterLowering,
               RegExpRequireLowering>(converter, ctx, rt);
}
