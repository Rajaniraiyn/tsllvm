// Included by DynToLLVM.cpp after the shared runtime ABI helpers.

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
    if constexpr (std::is_same_v<Op, dyn::ObjectGetOp> ||
                  std::is_same_v<Op, dyn::ObjectGetI32Op>)
      args.push_back(rt.cacheSlot(rw, loc));
    if constexpr (std::is_same_v<Op, dyn::ObjectSetOp> ||
                  std::is_same_v<Op, dyn::ObjectSetI32Op>)
      args.push_back(rt.constI64(rw, loc, op.getMode()));
    StringRef callee = entry;
    if constexpr (std::is_same_v<Op, dyn::ObjectGetOp>) {
      auto elements =
          op->template getAttrOfType<IntegerAttr>("hinted_elements");
      if (elements && !rt.options.forceIntrinsicMiss) {
        callee = "tsllvm_rt_object_get_elements_hinted";
        args.push_back(rt.constI64(rw, loc, elements.getInt()));
      } else if (rt.bindingFacts.hasNumberKey(op))
        callee = "tsllvm_rt_object_get_number_key";
      else if (rt.options.literalPropertyCache &&
               rt.bindingFacts.hasLiteralKey(op)) {
        auto slot = op->template getAttrOfType<IntegerAttr>("hinted_slot");
        if (slot && !rt.options.forceIntrinsicMiss) {
          callee = "tsllvm_rt_object_get_hinted";
          args.push_back(rt.constI64(rw, loc, slot.getInt()));
        } else
          callee = "tsllvm_rt_object_get_literal";
      }
    }
    if constexpr (std::is_same_v<Op, dyn::ObjectSetOp>) {
      if (rt.bindingFacts.hasNumberKey(op))
        callee = "tsllvm_rt_object_set_number_key";
      else if (rt.options.literalPropertyCache &&
               rt.bindingFacts.hasLiteralKey(op)) {
        callee = "tsllvm_rt_object_set_literal";
        args.push_back(rt.cacheSlot(rw, loc));
      }
    }
    rw.replaceOp(op, rt.call(rw, loc, callee, rt.i64(), args));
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
    CALL_LAYOUT(tsllvm_rt_namespace_export, adaptor.getObject(),
                adaptor.getKey(), reader,
                rt.constI64(rw, loc, rt.immediate(marker)));
    rw.eraseOp(op);
    return success();
  }
};

static void addObjectLowering(RewritePatternSet &patterns,
                              const TypeConverter &converter, MLIRContext *ctx,
                              Runtime &rt) {
  patterns.add<PropertyAccessLowering<dyn::ObjectGetI32Op>>(
      converter, ctx, rt, "tsllvm_rt_object_get_i32_key");
  patterns.add<PropertyAccessLowering<dyn::ObjectSetI32Op>>(
      converter, ctx, rt, "tsllvm_rt_object_set_i32_key");
  patterns.add<RuntimeCallLowering<dyn::ObjectNewOp, nullptr,
                                   decltype(&tsllvm_rt_object_new)>>(
      converter, ctx, rt, "tsllvm_rt_object_new");
  patterns.add<RuntimeCallLowering<dyn::NamespaceNewOp, nullptr,
                                   decltype(&tsllvm_rt_namespace_new)>>(
      converter, ctx, rt, "tsllvm_rt_namespace_new");
  patterns.add<NamespaceExportLowering<dyn::NamespaceExportOp>,
               NamespaceExportLowering<dyn::NamespaceMarkerOp>>(converter, ctx,
                                                                rt);
  patterns.add<RuntimeCallLowering<dyn::ObjectOwnExportOp>>(
      converter, ctx, rt, "tsllvm_rt_object_own_export");
  patterns.add<RuntimeCallLowering<dyn::ForInOp>>(converter, ctx, rt,
                                                  "tsllvm_rt_for_in");
  patterns.add<RuntimeCallLowering<dyn::ForInNextOp>>(converter, ctx, rt,
                                                      "tsllvm_rt_for_in_next");
  patterns.add<RuntimeCallLowering<dyn::PropertyKeyOp>>(
      converter, ctx, rt, "tsllvm_rt_property_key");
  patterns.add<PropertyAccessLowering<dyn::ObjectGetOp>>(
      converter, ctx, rt, "tsllvm_rt_object_get");
  patterns.add<
      RuntimeCallLowering<dyn::ObjectDefineOp, &dyn::ObjectDefineOp::getMode,
                          decltype(&tsllvm_rt_object_define)>>(
      converter, ctx, rt, "tsllvm_rt_object_define");
  patterns.add<PropertyAccessLowering<dyn::ObjectSetOp>>(
      converter, ctx, rt, "tsllvm_rt_object_set");
  patterns.add<
      RuntimeCallLowering<dyn::ObjectDeleteOp, &dyn::ObjectDeleteOp::getMode>>(
      converter, ctx, rt, "tsllvm_rt_object_delete");
  patterns.add<RuntimeCallLowering<dyn::ObjectHasOp>>(converter, ctx, rt,
                                                      "tsllvm_rt_object_has");
  patterns.add<RuntimeCallLowering<dyn::InstanceOfOp>>(converter, ctx, rt,
                                                       "tsllvm_rt_instanceof");
}
