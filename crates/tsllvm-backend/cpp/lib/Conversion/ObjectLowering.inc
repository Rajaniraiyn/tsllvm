// Included by DynToLLVM.cpp after the shared runtime ABI helpers.

namespace {

template <typename Op> struct PropertyAccessLowering : RtPattern<Op> {
  using RtPattern<Op>::rt;
  using typename RtPattern<Op>::OpAdaptor;

  PropertyAccessLowering(const TypeConverter &tc, MLIRContext *ctx, Runtime &rt,
                         StringRef entry)
      : RtPattern<Op>(tc, ctx, rt), entry(entry) {}

  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    SmallVector<Value> args(adaptor.getOperands());
    if constexpr (std::is_same_v<Op, dyn::ObjectGetI32Op>)
      args.push_back(rt.cacheSlot(rw, loc));
    if constexpr (std::is_same_v<Op, dyn::ObjectSetOp> ||
                  std::is_same_v<Op, dyn::ObjectSetI32Op>)
      args.push_back(rt.constI64(rw, loc, op.getMode()));
    StringRef callee = entry;
    if constexpr (std::is_same_v<Op, dyn::ObjectGetOp>) {
      auto elements = op.getHintedElementsAttr();
      bool hintedElements = elements && !rt.options.forceIntrinsicMiss;
      bool numericKey = rt.hasNumberKey(op);
      StringAttr literal =
          !hintedElements && !numericKey && rt.options.literalPropertyCache
              ? rt.literalKey(op)
              : StringAttr{};
      args.push_back(literal ? rt.literalReadCache(rw, loc)
                             : rt.cacheSlot(rw, loc));
      if (hintedElements) {
        callee = "tsllvm_rt_object_get_elements_hinted";
        args.push_back(rt.constI64(rw, loc, elements.getInt()));
      } else if (numericKey)
        callee = "tsllvm_rt_object_get_number_key";
      else if (literal) {
        args.push_back(rt.stringStorage(rw, loc, literal.getValue()));
        // The slot hint is a constant argument; no hint is UINT64_MAX.
        auto slot = op.getHintedSlotAttr();
        callee = "tsllvm_rt_object_get_literal";
        args.push_back(rt.constI64(rw, loc,
                                   slot && !rt.options.forceIntrinsicMiss
                                       ? static_cast<uint64_t>(slot.getInt())
                                       : UINT64_MAX));
      }
    }
    if constexpr (std::is_same_v<Op, dyn::ObjectSetOp>) {
      if (rt.hasNumberKey(op))
        callee = "tsllvm_rt_object_set_number_key";
      else if (rt.options.literalPropertyCache && rt.literalKey(op)) {
        callee = "tsllvm_rt_object_set_literal";
        args.push_back(rt.cacheSlot(rw, loc));
      }
    }
    rw.replaceOp(op, rt.call(rw, loc, callee, args));
    return success();
  }

  StringRef entry;
};

template <typename Op> struct NamespaceExportLowering : RtPattern<Op> {
  using RtPattern<Op>::RtPattern;
  using RtPattern<Op>::rt;
  using typename RtPattern<Op>::OpAdaptor;

  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value reader;
    tsv_immediate marker;
    if constexpr (std::is_same_v<Op, dyn::NamespaceExportOp>) {
      reader = LLVM::AddressOfOp::create(rw, loc, rt.ptr(), op.getReaderAttr());
      marker = TSV_IMM_UNDEFINED;
    } else {
      reader = LLVM::ZeroOp::create(rw, loc, rt.ptr());
      marker = TSV_IMM_TRUE;
    }
    rt.call(rw, loc, "tsllvm_rt_namespace_export",
            {adaptor.getObject(), adaptor.getKey(), reader,
             rt.constI64(rw, loc, rt.immediate(marker))});
    rw.eraseOp(op);
    return success();
  }
};

} // namespace

void populateObjectPatterns(const TypeConverter &converter,
                            RewritePatternSet &patterns, Runtime &rt) {
  MLIRContext *ctx = patterns.getContext();
  patterns.add<PropertyAccessLowering<dyn::ObjectGetI32Op>>(
      converter, ctx, rt, "tsllvm_rt_object_get_i32_key");
  patterns.add<PropertyAccessLowering<dyn::ObjectSetI32Op>>(
      converter, ctx, rt, "tsllvm_rt_object_set_i32_key");
  patterns.add<RuntimeCallLowering<dyn::ObjectNewOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::NamespaceNewOp>>(converter, ctx, rt);
  patterns.add<NamespaceExportLowering<dyn::NamespaceExportOp>,
               NamespaceExportLowering<dyn::NamespaceMarkerOp>>(converter, ctx,
                                                                rt);
  patterns.add<RuntimeCallLowering<dyn::ObjectOwnExportOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::ForInOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::ForInNextOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::PropertyKeyOp>>(converter, ctx, rt);
  patterns.add<PropertyAccessLowering<dyn::ObjectGetOp>>(
      converter, ctx, rt, "tsllvm_rt_object_get");
  patterns.add<RuntimeCallLowering<dyn::ObjectDefineOp>>(converter, ctx, rt);
  patterns.add<PropertyAccessLowering<dyn::ObjectSetOp>>(
      converter, ctx, rt, "tsllvm_rt_object_set");
  patterns.add<RuntimeCallLowering<dyn::ObjectDeleteOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::ObjectHasOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::InstanceOfOp>>(converter, ctx, rt);
}
