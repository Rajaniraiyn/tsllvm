namespace {

struct Test262InstallLowering : RtPattern<dyn::Test262InstallOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::Test262InstallOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rt.call(rw, op.getLoc(), "tsllvm_rt_test262_install", rt.voidTy(), {});
    rw.eraseOp(op);
    return success();
  }
};

struct Test262ScriptLowering : RtPattern<dyn::Test262ScriptOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::Test262ScriptOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    StringRef source = op.getSource();
    Value entry =
        LLVM::AddressOfOp::create(rw, loc, rt.ptr(), op.getEntryAttr());
    rt.call(rw, loc, "tsllvm_rt_test262_register", rt.voidTy(),
            {rt.bytesPtr(rw, loc, source), rt.constI64(rw, loc, source.size()),
             entry});
    rw.eraseOp(op);
    return success();
  }
};

struct Test262LexicalRefLowering : RtPattern<dyn::Test262LexicalRefOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::Test262LexicalRefOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    StringRef name = op.getName();
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_test262_lexical_ref", rt.ptr(),
                             {rt.bytesPtr(rw, loc, name),
                              rt.constI64(rw, loc, name.size())}));
    return success();
  }
};

} // namespace

void populateTest262Patterns(const TypeConverter &converter,
                             RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<Test262InstallLowering, Test262ScriptLowering,
               Test262LexicalRefLowering>(converter, patterns.getContext(), rt);
}
