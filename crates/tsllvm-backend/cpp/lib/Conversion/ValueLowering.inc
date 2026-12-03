// Constants, unary operators, truthiness, and local and global slots.

static std::string globalSlotName(StringRef name) {
  return (TSLLVM_GLOBAL_SLOT_PREFIX + name).str();
}

namespace {

template <typename OpTy, tsv_immediate Kind>
struct ConstLowering : RtPattern<OpTy> {
  using RtPattern<OpTy>::RtPattern;
  LogicalResult matchAndRewrite(OpTy op, typename OpTy::Adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op,
                 this->rt.constI64(rw, op.getLoc(), this->rt.immediate(Kind)));
    return success();
  }
};

struct BoolLowering : RtPattern<dyn::BoolOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::BoolOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.constI64(rw, op.getLoc(),
                                 rt.immediate(op.getValue() ? TSV_IMM_TRUE
                                                            : TSV_IMM_FALSE)));
    return success();
  }
};

struct NumberLowering : RtPattern<dyn::NumberOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::NumberOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    llvm::APFloat v = op.getValueAttr().getValue();
    uint64_t bits =
        v.isNaN() ? TSV_CANONICAL_NAN : v.bitcastToAPInt().getZExtValue();
    uint64_t offset = rt.options.useJscEncoding ? TSV_JSC_DOUBLE_OFFSET : 0;
    rw.replaceOp(
        op, rt.constI64(rw, op.getLoc(), tsv_encode_double_bits(bits, offset)));
    return success();
  }
};

struct StringLowering : RtPattern<dyn::StringOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::StringOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.stringValue(rw, op.getLoc(), op.getValue()));
    return success();
  }
};

struct ImageStringLowering : RtPattern<dyn::ImageStringOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::ImageStringOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    StringRef bytes = op.getValue();
    if (bytes.size() > TSLLVM_MAX_STRING_LENGTH ||
        llvm::any_of(bytes, [](unsigned char ch) { return ch > 127; }))
      return op.emitOpError("expected a bounded ASCII string");
    Location loc = op.getLoc();
    auto &image = rt.strings[bytes].image;
    if (!image) {
      OpBuilder::InsertionGuard guard(rw);
      rw.setInsertionPointToStart(rt.module.getBody());
      // Use the runtime's static tsstr representation. Only the loader
      // relocates the units pointer; there are no heap-owned outgoing edges.
      SmallVector<int16_t> units;
      units.append(bytes.begin(), bytes.end());
      units.push_back(0);
      auto i16 = rw.getI16Type();
      auto dataType = LLVM::LLVMArrayType::get(i16, units.size());
      auto tensor =
          RankedTensorType::get({static_cast<int64_t>(units.size())}, i16);
      std::string name = ("tsjs.image.string." + Twine(rt.counter++)).str();
      auto data = LLVM::GlobalOp::create(
          rw, loc, dataType, true, LLVM::Linkage::Private, name + ".units",
          DenseIntElementsAttr::get(tensor, llvm::ArrayRef(units)), 2);
      auto layout = LLVM::LLVMStructType::getLiteral(
          rw.getContext(),
          {rt.i32(), rt.i32(), rt.i32(), rt.i32(), rt.ptr(), rt.ptr()});
      image =
          LLVM::GlobalOp::create(rw, loc, layout, true, LLVM::Linkage::Private,
                                 name, Attribute{}, alignof(tsstr));
      rw.setInsertionPointToStart(
          rw.createBlock(&image.getInitializerRegion()));
      Value header = LLVM::ZeroOp::create(rw, loc, layout);
      Value kind = rt.constI32(rw, loc, TSV_HEAP_STRING);
      Value length = rt.constI32(rw, loc, bytes.size());
      Value pointer = LLVM::AddressOfOp::create(rw, loc, data);
      header = LLVM::InsertValueOp::create(rw, loc, header, kind,
                                           ArrayRef<int64_t>{2});
      header = LLVM::InsertValueOp::create(rw, loc, header, length,
                                           ArrayRef<int64_t>{3});
      header = LLVM::InsertValueOp::create(rw, loc, header, pointer,
                                           ArrayRef<int64_t>{4});
      LLVM::ReturnOp::create(rw, loc, ValueRange{header});
    }
    Value ptr = LLVM::AddressOfOp::create(rw, loc, image);
    Value boxed = LLVM::PtrToIntOp::create(rw, loc, rt.i64(), ptr);
    if (!rt.options.useJscEncoding)
      boxed = LLVM::OrOp::create(rw, loc, boxed,
                                 rt.constI64(rw, loc, TSV_NANBOX_STRING));
    rw.replaceOp(op, boxed);
    return success();
  }
};

struct UnaryLowering : RtPattern<dyn::UnaryOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::UnaryOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    std::string fn =
        ("tsllvm_rt_unary_" + dyn::stringifyUnaryKind(op.getKind())).str();
    rw.replaceOp(op, rt.call(rw, op.getLoc(), fn, {adaptor.getOperand()}));
    return success();
  }
};

struct TruthyLowering : RtPattern<dyn::TruthyOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::TruthyOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value r = rt.call(rw, loc, "tsllvm_rt_truthy", {adaptor.getValue()});
    Value zero =
        LLVM::ConstantOp::create(rw, loc, rt.i32(), rw.getI32IntegerAttr(0));
    rw.replaceOp(
        op, LLVM::ICmpOp::create(rw, loc, LLVM::ICmpPredicate::ne, r, zero));
    return success();
  }
};

struct IsNullishLowering : RtPattern<dyn::IsNullishOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::IsNullishOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value isNull = LLVM::ICmpOp::create(
        rw, loc, LLVM::ICmpPredicate::eq, adaptor.getValue(),
        rt.constI64(rw, loc, rt.immediate(TSV_IMM_NULL)));
    Value isUndefined = LLVM::ICmpOp::create(
        rw, loc, LLVM::ICmpPredicate::eq, adaptor.getValue(),
        rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED)));
    rw.replaceOp(op, LLVM::OrOp::create(rw, loc, isNull, isUndefined));
    return success();
  }
};

struct LocalLowering : RtPattern<dyn::LocalOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::LocalOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value one = rt.constI64(rw, loc, 1);
    Value slot = LLVM::AllocaOp::create(
        rw, loc, rt.ptr(), layoutType<tscell>(rt), one, alignof(tscell));
    LLVM::StoreOp::create(
        rw, loc, rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED)), slot);
    rw.replaceOp(op, slot);
    return success();
  }
};

struct GlobalLowering : RtPattern<dyn::GlobalOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::GlobalOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    LLVM::GlobalOp::create(
        rw, op.getLoc(), layoutType<tscell>(rt), /*isConstant=*/false,
        LLVM::Linkage::Internal, globalSlotName(op.getSymName()),
        rw.getI64IntegerAttr(static_cast<int64_t>(
            rt.immediate(op.getLexical() ? TSV_IMM_HOLE : TSV_IMM_UNDEFINED))),
        alignof(tscell));
    rw.eraseOp(op);
    return success();
  }
};

struct GlobalRefLowering : RtPattern<dyn::GlobalRefOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::GlobalRefOp op, OpAdaptor,
                                ConversionPatternRewriter &rw) const override {
    auto sym =
        FlatSymbolRefAttr::get(rw.getContext(), globalSlotName(op.getName()));
    rw.replaceOp(op, LLVM::AddressOfOp::create(rw, op.getLoc(), rt.ptr(), sym));
    return success();
  }
};

struct LoadLowering : RtPattern<dyn::LoadOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::LoadOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto load = LLVM::LoadOp::create(rw, op.getLoc(), layoutType<tscell>(rt),
                                     adaptor.getRef());
    if (rt.privateSlots.contains(op.getRef()))
      load.setTbaaAttr(privateSlotTbaa(rw));
    rw.replaceOp(op, load);
    return success();
  }
};

struct StoreLowering : RtPattern<dyn::StoreOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::StoreOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    auto store = LLVM::StoreOp::create(rw, op.getLoc(), adaptor.getValue(),
                                       adaptor.getRef());
    if (rt.privateSlots.contains(op.getRef()))
      store.setTbaaAttr(privateSlotTbaa(rw));
    rw.eraseOp(op);
    return success();
  }
};

struct CheckInitLowering : RtPattern<dyn::CheckInitOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::CheckInitOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    std::optional<StringRef> diagnostic = op.getMessage();
    std::string message = diagnostic ? diagnostic->str()
                                     : "Cannot access '" + op.getName().str() +
                                           "' before initialization";
    Value bytes = rt.bytesPtr(rw, loc, message);
    Value len = rt.constI64(rw, loc, message.size());
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_check_init",
                             {adaptor.getValue(), bytes, len}));
    return success();
  }
};

} // namespace

void populateValuePatterns(const TypeConverter &converter,
                           RewritePatternSet &patterns, Runtime &rt) {
  patterns
      .add<ConstLowering<dyn::UndefinedOp, TSV_IMM_UNDEFINED>,
           ConstLowering<dyn::NullOp, TSV_IMM_NULL>,
           ConstLowering<dyn::HoleOp, TSV_IMM_HOLE>, BoolLowering,
           NumberLowering, StringLowering, ImageStringLowering, UnaryLowering,
           TruthyLowering, IsNullishLowering, LocalLowering, GlobalLowering,
           GlobalRefLowering, LoadLowering, StoreLowering, CheckInitLowering>(
          converter, patterns.getContext(), rt);
}
