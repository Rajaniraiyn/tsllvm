// Included by DynToLLVM.cpp after the shared runtime ABI helpers.

template <typename Op> struct ObjectLowering : RtPattern<Op> {
  using RtPattern<Op>::rt;
  using typename RtPattern<Op>::OpAdaptor;

  ObjectLowering(const TypeConverter &tc, MLIRContext *ctx, Runtime &rt,
                 StringRef entry)
      : RtPattern<Op>(tc, ctx, rt), entry(entry) {}

  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    SmallVector<Value> args(adaptor.getOperands());
    if constexpr (std::is_same_v<Op, dyn::ObjectGetOp>)
      args.push_back(rt.cacheSlot(rw, loc));
    if constexpr (std::is_same_v<Op, dyn::ObjectDefineOp> ||
                  std::is_same_v<Op, dyn::ObjectSetOp> ||
                  std::is_same_v<Op, dyn::ObjectDeleteOp>)
      args.push_back(rt.constI64(rw, loc, op.getMode()));
    if constexpr (std::is_same_v<Op, dyn::ErrorConstructorOp>)
      args.push_back(rt.constI64(rw, loc, op.getKind()));
    rw.replaceOp(op,
                 rt.call(rw, loc, entry,
                         std::is_same_v<Op, dyn::ForInOp> ? rt.ptr() : rt.i64(),
                         args));
    return success();
  }

  StringRef entry;
};

static void addObjectLowering(RewritePatternSet &patterns,
                              const TypeConverter &converter, MLIRContext *ctx,
                              Runtime &rt) {
  patterns.add<ObjectLowering<dyn::ObjectNewOp>>(converter, ctx, rt,
                                                 "tsllvm_rt_object_new");
  patterns.add<ObjectLowering<dyn::NamespaceNewOp>>(converter, ctx, rt,
                                                    "tsllvm_rt_namespace_new");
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
  patterns.add<ObjectLowering<dyn::ObjectDefineOp>>(converter, ctx, rt,
                                                    "tsllvm_rt_object_define");
  patterns.add<ObjectLowering<dyn::ObjectSetOp>>(converter, ctx, rt,
                                                 "tsllvm_rt_object_set");
  patterns.add<ObjectLowering<dyn::ObjectDeleteOp>>(converter, ctx, rt,
                                                    "tsllvm_rt_object_delete");
  patterns.add<ObjectLowering<dyn::ObjectHasOp>>(converter, ctx, rt,
                                                 "tsllvm_rt_object_has");
  patterns.add<ObjectLowering<dyn::InstanceOfOp>>(converter, ctx, rt,
                                                  "tsllvm_rt_instanceof");
  patterns.add<ObjectLowering<dyn::ErrorConstructorOp>>(
      converter, ctx, rt, "tsllvm_rt_error_constructor");
}
