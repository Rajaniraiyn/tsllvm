static Value decodeNumber(OpBuilder &builder, Location loc, Value boxed,
                          Runtime &rt) {
  if (rt.options.useJscEncoding) {
    Value offset = rt.constI64(builder, loc, TSV_JSC_DOUBLE_OFFSET);
    boxed = LLVM::SubOp::create(builder, loc, boxed, offset);
  }
  return LLVM::BitcastOp::create(builder, loc, builder.getF64Type(), boxed);
}

static Value encodeNumber(OpBuilder &builder, Location loc, Value number,
                          bool nonNaN, Runtime &rt) {
  Value boxed = LLVM::BitcastOp::create(builder, loc, rt.i64(), number);
  if (!nonNaN) {
    Value isNan = LLVM::FCmpOp::create(builder, loc, LLVM::FCmpPredicate::uno,
                                       number, number);
    Value nan = rt.constI64(builder, loc, TSV_CANONICAL_NAN);
    boxed = LLVM::SelectOp::create(builder, loc, isNan, nan, boxed);
  }
  if (rt.options.useJscEncoding) {
    Value offset = rt.constI64(builder, loc, TSV_JSC_DOUBLE_OFFSET);
    boxed = LLVM::AddOp::create(builder, loc, boxed, offset);
  }
  return boxed;
}

// Immutable environments and resume layouts use ABI words carrying native
// bits. The type comes from the layout instead of a JavaScript value tag.
Value nativeSlotBits(OpBuilder &builder, Location loc, Value value,
                     Runtime &rt) {
  Type type = value.getType();
  if (isa<LLVM::LLVMPointerType>(type))
    return LLVM::PtrToIntOp::create(builder, loc, rt.i64(), value);
  if (type.isF64())
    return LLVM::BitcastOp::create(builder, loc, rt.i64(), value);
  if (type != rt.i64())
    return LLVM::ZExtOp::create(builder, loc, rt.i64(), value);
  return value;
}

Value fromNativeSlotBits(OpBuilder &builder, Location loc, Value bits,
                         Type type) {
  if (type == bits.getType())
    return bits;
  if (isa<LLVM::LLVMPointerType>(type))
    return LLVM::IntToPtrOp::create(builder, loc, type, bits);
  if (type.isF64())
    return LLVM::BitcastOp::create(builder, loc, type, bits);
  return LLVM::TruncOp::create(builder, loc, type, bits);
}

namespace {

struct UnboxScalarLowering : RtPattern<dyn::UnboxScalarOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::UnboxScalarOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value value = adaptor.getValue();
    if (op.getResult().getType().isF64())
      rw.replaceOp(op, decodeNumber(rw, loc, value, rt));
    else if (op.getResult().getType().isInteger(32))
      rw.replaceOpWithNewOp<LLVM::FPToSIOp>(op, rt.i32(),
                                            decodeNumber(rw, loc, value, rt));
    else if (isa<LLVM::LLVMPointerType>(op.getResult().getType())) {
      if (!rt.options.useJscEncoding)
        value = LLVM::AndOp::create(rw, loc, value,
                                    rt.constI64(rw, loc, TSV_POINTER_MASK));
      rw.replaceOpWithNewOp<LLVM::IntToPtrOp>(op, rt.ptr(), value);
    } else
      rw.replaceOpWithNewOp<LLVM::ICmpOp>(
          op, LLVM::ICmpPredicate::eq, value,
          rt.constI64(rw, loc, rt.immediate(TSV_IMM_TRUE)));
    return success();
  }
};

struct BoxScalarLowering : RtPattern<dyn::BoxScalarOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::BoxScalarOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value value = adaptor.getValue();
    if (value.getType().isF64())
      rw.replaceOp(op, encodeNumber(rw, loc, value, op.getNonNan(), rt));
    else if (value.getType().isInteger(32)) {
      Value number = LLVM::SIToFPOp::create(rw, loc, rw.getF64Type(), value);
      rw.replaceOp(op, encodeNumber(rw, loc, number, true, rt));
    } else if (isa<LLVM::LLVMPointerType>(value.getType())) {
      Value bits = LLVM::PtrToIntOp::create(rw, loc, rt.i64(), value);
      if (!rt.options.useJscEncoding)
        bits = LLVM::OrOp::create(rw, loc, bits,
                                  rt.constI64(rw, loc, TSV_NANBOX_STRING));
      rw.replaceOp(op, bits);
    } else {
      Value yes = rt.constI64(rw, loc, rt.immediate(TSV_IMM_TRUE));
      Value no = rt.constI64(rw, loc, rt.immediate(TSV_IMM_FALSE));
      rw.replaceOpWithNewOp<LLVM::SelectOp>(op, value, yes, no);
    }
    return success();
  }
};

// ToInt32 and ToUint32 produce the same word. The consumer chooses whether to
// interpret it as signed. Outside the native range the runtime extracts the
// low word directly from the binary64 significand.
static Value lowerNumberToInt32(ConversionPatternRewriter &rw, Location loc,
                                Value number, Block *before, Runtime &rt) {
  if (rt.options.forceIntrinsicMiss)
    return rt.call(rw, loc, "tsllvm_rt_number_to_int32", rt.i32(), {number});

  Block *entry = rw.getInsertionBlock();
  Block *fast = rw.createBlock(before);
  Block *slow = rw.createBlock(before);
  Block *join = rw.createBlock(before);
  BlockArgument result = join->addArgument(rt.i32(), loc);

  rw.setInsertionPointToEnd(entry);
  Value bits = LLVM::BitcastOp::create(rw, loc, rt.i64(), number);
  Value magnitude =
      LLVM::AndOp::create(rw, loc, bits, rt.constI64(rw, loc, INT64_MAX));
  Value limit = rt.constI64(rw, loc, UINT64_C(0x43e0000000000000));
  Value fits =
      LLVM::ICmpOp::create(rw, loc, LLVM::ICmpPredicate::ult, magnitude, limit);
  auto branch = LLVM::CondBrOp::create(rw, loc, fits, fast, ValueRange{}, slow,
                                       ValueRange{});
  branch.setBranchWeightsAttr(rw.getDenseI32ArrayAttr({2000, 1}));

  rw.setInsertionPointToEnd(fast);
  Value wide = LLVM::CallIntrinsicOp::create(
                   rw, loc, rt.i64(), rw.getStringAttr("llvm.fptosi.sat"),
                   ValueRange{number})
                   .getResult(0);
  Value low = LLVM::TruncOp::create(rw, loc, rt.i32(), wide);
  LLVM::BrOp::create(rw, loc, ValueRange{low}, join);

  rw.setInsertionPointToEnd(slow);
  Value converted =
      rt.call(rw, loc, "tsllvm_rt_number_to_int32", rt.i32(), {number});
  LLVM::BrOp::create(rw, loc, ValueRange{converted}, join);

  rw.setInsertionPointToEnd(join);
  return result;
}

struct NumberToInt32Lowering : RtPattern<dyn::NumberToInt32Op> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::NumberToInt32Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Block *entry = op->getBlock();
    Block *exit = rw.splitBlock(entry, op->getIterator());
    rw.setInsertionPointToEnd(entry);
    Value word =
        lowerNumberToInt32(rw, op.getLoc(), adaptor.getNumber(), exit, rt);
    LLVM::BrOp::create(rw, op.getLoc(), ValueRange{}, exit);
    rw.replaceOp(op, word);
    return success();
  }
};

struct StringRefLiteralLowering : RtPattern<dyn::StringRefLiteralOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::StringRefLiteralOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.stringValue(rw, op.getLoc(), op.getValue(), true));
    return success();
  }
};

template <typename Op> struct StringRefPredicateLowering : RtPattern<Op> {
  using RtPattern<Op>::RtPattern;
  using RtPattern<Op>::rt;
  using typename RtPattern<Op>::OpAdaptor;

  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    StringRef helper = std::is_same_v<Op, dyn::StringRefTruthyOp>
                           ? "tsllvm_rt_string_ref_truthy"
                           : "tsllvm_rt_string_ref_equal";
    Value result =
        rt.call(rw, op.getLoc(), helper, rt.i32(), adaptor.getOperands());
    rw.template replaceOpWithNewOp<LLVM::TruncOp>(op, rw.getI1Type(), result);
    return success();
  }
};

} // namespace

void populateScalarPatterns(const TypeConverter &converter,
                            RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<UnboxScalarLowering, BoxScalarLowering, NumberToInt32Lowering,
               StringRefLiteralLowering,
               StringRefPredicateLowering<dyn::StringRefTruthyOp>,
               StringRefPredicateLowering<dyn::StringRefEqualOp>>(
      converter, patterns.getContext(), rt);
}
