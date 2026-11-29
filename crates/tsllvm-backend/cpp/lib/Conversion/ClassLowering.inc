// Included by DynToLLVM.cpp after the shared runtime ABI helpers.

template <typename Op> struct ClassLowering : RtPattern<Op> {
  using RtPattern<Op>::rt;
  using typename RtPattern<Op>::OpAdaptor;

  ClassLowering(const TypeConverter &tc, MLIRContext *ctx, Runtime &rt,
                StringRef entry)
      : RtPattern<Op>(tc, ctx, rt), entry(entry) {}

  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    SmallVector<Value> args(adaptor.getOperands());
    if constexpr (std::is_same_v<Op, dyn::ClassMethodOp> ||
                  std::is_same_v<Op, dyn::ClassFieldOp> ||
                  std::is_same_v<Op, dyn::ClassStaticOp> ||
                  std::is_same_v<Op, dyn::SuperSetOp>) {
      args.push_back(rt.constI64(rw, loc, op.getMode()));
    }
    if constexpr (std::is_same_v<Op, dyn::SuperCallOp>) {
      ValueRange values = adaptor.getArgs();
      Value buffer = rt.stackArgs(rw, op, values);
      if (!buffer)
        return rw.notifyMatchFailure(op, "expected a function body");
      args.resize(4);
      args.push_back(buffer);
      args.push_back(rt.constI64(rw, loc, values.size()));
    }
    if constexpr (std::is_same_v<Op, dyn::HomeSetOp>) {
      rt.call(rw, loc, entry, rt.voidTy(), args);
      rw.eraseOp(op);
    } else {
      rw.replaceOp(op, rt.call(rw, loc, entry, rt.i64(), args));
    }
    return success();
  }

  StringRef entry;
};

static void addClassLowering(RewritePatternSet &patterns,
                             const TypeConverter &converter, MLIRContext *ctx,
                             Runtime &rt) {
  patterns.add<ClassLowering<dyn::ClassParentOp>>(converter, ctx, rt,
                                                  "tsllvm_rt_class_parent");
  patterns.add<ClassLowering<dyn::ClassCreateOp>>(converter, ctx, rt,
                                                  "tsllvm_rt_class_create");
  patterns.add<ClassLowering<dyn::ClassPrototypeOp>>(
      converter, ctx, rt, "tsllvm_rt_class_prototype");
  patterns.add<ClassLowering<dyn::FunctionSetNameOp>>(
      converter, ctx, rt, "tsllvm_rt_function_set_name");
  patterns.add<ClassLowering<dyn::ClassStaticKeyOp>>(
      converter, ctx, rt, "tsllvm_rt_class_static_key");
  patterns.add<ClassLowering<dyn::ClassMethodOp>>(converter, ctx, rt,
                                                  "tsllvm_rt_class_method");
  patterns.add<ClassLowering<dyn::ClassFieldOp>>(converter, ctx, rt,
                                                 "tsllvm_rt_class_field");
  patterns.add<ClassLowering<dyn::ClassStaticOp>>(converter, ctx, rt,
                                                  "tsllvm_rt_class_static");
  patterns.add<ClassLowering<dyn::HomeSetOp>>(converter, ctx, rt,
                                              "tsllvm_rt_home_set");
  patterns.add<ClassLowering<dyn::HomeGetOp>>(converter, ctx, rt,
                                              "tsllvm_rt_home_get");
  patterns.add<ClassLowering<dyn::HomeBaseOp>>(converter, ctx, rt,
                                               "tsllvm_rt_home_base");
  patterns.add<ClassLowering<dyn::PrivateHasOp>>(converter, ctx, rt,
                                                 "tsllvm_rt_private_has");
  patterns.add<ClassLowering<dyn::PrivateGetOp>>(converter, ctx, rt,
                                                 "tsllvm_rt_private_get");
  patterns.add<ClassLowering<dyn::PrivateSetOp>>(converter, ctx, rt,
                                                 "tsllvm_rt_private_set");
  patterns.add<ClassLowering<dyn::SuperGetOp>>(converter, ctx, rt,
                                               "tsllvm_rt_super_get");
  patterns.add<ClassLowering<dyn::SuperSetOp>>(converter, ctx, rt,
                                               "tsllvm_rt_super_set");
  patterns.add<ClassLowering<dyn::SuperDeleteOp>>(converter, ctx, rt,
                                                  "tsllvm_rt_super_delete");
  patterns.add<ClassLowering<dyn::SuperCallOp>>(converter, ctx, rt,
                                                "tsllvm_rt_super_call");
  patterns.add<ClassLowering<dyn::ConstructorThisOp>>(
      converter, ctx, rt, "tsllvm_rt_constructor_this");
  patterns.add<ClassLowering<dyn::ConstructorReturnOp>>(
      converter, ctx, rt, "tsllvm_rt_constructor_return");
}
