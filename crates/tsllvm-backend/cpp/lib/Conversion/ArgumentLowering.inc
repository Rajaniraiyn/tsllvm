struct ArgLowering : RtPattern<dyn::ArgOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::ArgOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value index = rt.constI64(rw, loc, op.getIndex());
    Value args = adaptor.getArgs(), count = adaptor.getCount();
    if (!rt.options.inlineArgumentLoads) {
      rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_arg", rt.i64(),
                               {args, count, index}));
      return success();
    }

    Block *entry = op->getBlock();
    Block *join = rw.splitBlock(entry, op->getIterator());
    Block *load = rw.createBlock(join);
    BlockArgument result = join->addArgument(rt.i64(), loc);

    // The argument buffer may be null when the caller supplied zero values.
    rw.setInsertionPointToEnd(entry);
    Value present =
        LLVM::ICmpOp::create(rw, loc, LLVM::ICmpPredicate::ult, index, count);
    Value missing = rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED));
    LLVM::CondBrOp::create(rw, loc, present, load, ValueRange{}, join,
                           ValueRange{missing});

    rw.setInsertionPointToEnd(load);
    Value slot = LLVM::GEPOp::create(rw, loc, rt.ptr(), rt.i64(), args,
                                     ValueRange{index});
    Value value = LLVM::LoadOp::create(rw, loc, rt.i64(), slot);
    LLVM::BrOp::create(rw, loc, ValueRange{value}, join);
    rw.replaceOp(op, result);
    return success();
  }
};
