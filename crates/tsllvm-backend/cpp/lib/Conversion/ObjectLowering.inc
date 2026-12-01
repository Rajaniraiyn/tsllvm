// Included by DynToLLVM.cpp after the shared runtime ABI helpers.

template <typename Op, typename Entry = void>
struct ObjectLowering : RtPattern<Op> {
  using RtPattern<Op>::rt;
  using typename RtPattern<Op>::OpAdaptor;

  ObjectLowering(const TypeConverter &tc, MLIRContext *ctx, Runtime &rt,
                 StringRef entry)
      : RtPattern<Op>(tc, ctx, rt), entry(entry) {}

  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    SmallVector<Value> args(adaptor.getOperands());
    if constexpr (std::is_same_v<Op, dyn::ObjectGetOp> ||
                  std::is_same_v<Op, dyn::ObjectGetI32Op>)
      args.push_back(rt.cacheSlot(rw, loc));
    if constexpr (std::is_same_v<Op, dyn::ObjectDefineOp> ||
                  std::is_same_v<Op, dyn::ObjectSetOp> ||
                  std::is_same_v<Op, dyn::ObjectSetI32Op> ||
                  std::is_same_v<Op, dyn::ObjectDeleteOp>)
      args.push_back(rt.constI64(rw, loc, op.getMode()));
    StringRef callee = entry;
    if constexpr (std::is_same_v<Op, dyn::ObjectGetOp>) {
      auto elements =
          op->template getAttrOfType<IntegerAttr>("hinted_elements");
      if (elements && !rt.forceIntrinsicMiss) {
        callee = "tsllvm_rt_object_get_elements_hinted";
        args.push_back(rt.constI64(rw, loc, elements.getInt()));
      } else if (rt.bindingFacts.hasNumberKey(op))
        callee = "tsllvm_rt_object_get_number_key";
      else if (rt.literalPropertyCache && rt.bindingFacts.hasLiteralKey(op)) {
        auto slot = op->template getAttrOfType<IntegerAttr>("hinted_slot");
        if (slot && !rt.forceIntrinsicMiss) {
          callee = "tsllvm_rt_object_get_hinted";
          args.push_back(rt.constI64(rw, loc, slot.getInt()));
        } else
          callee = "tsllvm_rt_object_get_literal";
      }
    }
    if constexpr (std::is_same_v<Op, dyn::ObjectSetOp>) {
      if (rt.bindingFacts.hasNumberKey(op))
        callee = "tsllvm_rt_object_set_number_key";
      else if (rt.literalPropertyCache && rt.bindingFacts.hasLiteralKey(op)) {
        callee = "tsllvm_rt_object_set_literal";
        args.push_back(rt.cacheSlot(rw, loc));
      }
    }
    if constexpr (std::is_void_v<Entry>)
      rw.replaceOp(
          op, rt.call(rw, loc, callee,
                      std::is_same_v<Op, dyn::ForInOp> ? rt.ptr() : rt.i64(),
                      args));
    else
      rw.replaceOp(op, callLayout(rt, rw, loc, entry,
                                  static_cast<Entry>(nullptr), args));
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
  patterns.add<ObjectLowering<dyn::ObjectGetI32Op>>(
      converter, ctx, rt, "tsllvm_rt_object_get_i32_key");
  patterns.add<ObjectLowering<dyn::ObjectSetI32Op>>(
      converter, ctx, rt, "tsllvm_rt_object_set_i32_key");
  patterns
      .add<ObjectLowering<dyn::ObjectNewOp, decltype(&tsllvm_rt_object_new)>>(
          converter, ctx, rt, "tsllvm_rt_object_new");
  patterns.add<
      ObjectLowering<dyn::NamespaceNewOp, decltype(&tsllvm_rt_namespace_new)>>(
      converter, ctx, rt, "tsllvm_rt_namespace_new");
  patterns.add<NamespaceExportLowering<dyn::NamespaceExportOp>,
               NamespaceExportLowering<dyn::NamespaceMarkerOp>>(converter, ctx,
                                                                rt);
  patterns.add<ObjectLowering<dyn::ObjectOwnExportOp>>(
      converter, ctx, rt, "tsllvm_rt_object_own_export");
  patterns.add<ObjectLowering<dyn::ForInOp>>(converter, ctx, rt,
                                             "tsllvm_rt_for_in");
  patterns.add<ObjectLowering<dyn::ForInNextOp>>(converter, ctx, rt,
                                                 "tsllvm_rt_for_in_next");
  patterns.add<ObjectLowering<dyn::PropertyKeyOp>>(converter, ctx, rt,
                                                   "tsllvm_rt_property_key");
  patterns.add<ObjectLowering<dyn::ObjectGetOp>>(converter, ctx, rt,
                                                 "tsllvm_rt_object_get");
  patterns.add<
      ObjectLowering<dyn::ObjectDefineOp, decltype(&tsllvm_rt_object_define)>>(
      converter, ctx, rt, "tsllvm_rt_object_define");
  patterns.add<ObjectLowering<dyn::ObjectSetOp>>(converter, ctx, rt,
                                                 "tsllvm_rt_object_set");
  patterns.add<ObjectLowering<dyn::ObjectDeleteOp>>(converter, ctx, rt,
                                                    "tsllvm_rt_object_delete");
  patterns.add<ObjectLowering<dyn::ObjectHasOp>>(converter, ctx, rt,
                                                 "tsllvm_rt_object_has");
  patterns.add<ObjectLowering<dyn::InstanceOfOp>>(converter, ctx, rt,
                                                  "tsllvm_rt_instanceof");
}
