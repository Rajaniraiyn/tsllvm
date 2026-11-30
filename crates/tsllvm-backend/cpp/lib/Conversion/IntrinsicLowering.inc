// Included by DynToLLVM.cpp after the shared runtime ABI helpers.

template <typename Op> struct IntrinsicLowering : RtPattern<Op> {
  using RtPattern<Op>::rt;
  using RtPattern<Op>::RtPattern;
  using typename RtPattern<Op>::OpAdaptor;

  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value result;
    if constexpr (std::is_same_v<Op, dyn::IntrinsicPristineOp>) {
      if (rt.forceIntrinsicMiss) {
        rw.replaceOpWithNewOp<LLVM::ConstantOp>(op, rw.getI1Type(),
                                                rw.getBoolAttr(false));
        return success();
      }
      Value id = rt.constI64(rw, loc, op.getId());
      Value pristine =
          rt.call(rw, loc, "tsllvm_rt_intrinsic_pristine", rt.i32(), {id});
      result = LLVM::TruncOp::create(rw, loc, rw.getI1Type(), pristine);
    } else if constexpr (std::is_same_v<Op, dyn::RealmGlobalOp>) {
      result = rt.call(rw, loc, "tsllvm_rt_realm_global", rt.i64(), {});
    } else if constexpr (std::is_same_v<Op, dyn::RealmConsoleOp>) {
      result = rt.call(rw, loc, "tsllvm_rt_realm_console", rt.i64(), {});
    } else if constexpr (std::is_same_v<Op, dyn::IntrinsicCallOp>) {
      ValueRange args = adaptor.getArgs();
      MathTarget math = mathTarget(op.getId());
      if (!math.intrinsic.empty() && args.size() == 1) {
        lowerMathUnary(op, args.front(), math.intrinsic, rt, rw);
        return success();
      }
      Value data = rt.stackArgs(rw, op, args);
      if (!data)
        return rw.notifyMatchFailure(op, "expected a function body");
      Value count = rt.constI64(rw, loc, args.size());
      if (!math.runtime.empty())
        result = rt.call(rw, loc, math.runtime, rt.i64(), {data, count});
      else
        result = rt.call(rw, loc, "tsllvm_rt_intrinsic_call", rt.i64(),
                         {rt.constI64(rw, loc, op.getId()), data, count});
    } else if constexpr (std::is_same_v<Op, dyn::IntrinsicValueOp>) {
      result = rt.call(rw, loc, "tsllvm_rt_intrinsic_value", rt.i64(),
                       {rt.constI64(rw, loc, op.getId())});
    } else if constexpr (std::is_same_v<Op, dyn::SloppyReceiverOp>) {
      result = rt.call(rw, loc, "tsllvm_rt_sloppy_receiver", rt.i64(),
                       {adaptor.getValue()});
    } else {
      StringRef name = op.getName();
      Value key = rt.bytesPtr(rw, loc, name);
      Value length = rt.constI64(rw, loc, name.size());
      Value allowMissing = rt.constI64(rw, loc, op.getAllowMissing());
      result = rt.call(rw, loc, "tsllvm_rt_realm_get", rt.i64(),
                       {key, length, allowMissing});
    }
    rw.replaceOp(op, result);
    return success();
  }
};
