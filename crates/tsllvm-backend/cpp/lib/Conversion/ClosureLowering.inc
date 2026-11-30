// Included by DynToLLVM.cpp after the shared runtime ABI helpers.

struct CellLowering : RtPattern<dyn::CellOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::CellOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    rw.replaceOp(op, rt.call(rw, op.getLoc(), "tsllvm_rt_cell", rt.ptr(),
                             {adaptor.getInitial()}));
    return success();
  }
};

struct ClosureLowering : RtPattern<dyn::ClosureOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::ClosureOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    Value code =
        LLVM::AddressOfOp::create(rw, loc, rt.ptr(), op.getEntryAttr());
    Value name = rt.stringValue(rw, loc, op.getName());
    Value source = rt.stringValue(rw, loc, op.getSource());
    Value arity = rt.constI64(rw, loc, op.getArity());
    Value ordinary = LLVM::ConstantOp::create(
        rw, loc, rt.i32(), rw.getI32IntegerAttr(op.getOrdinary()));
    Value count = rt.constI64(rw, loc, adaptor.getCaptures().size());
    Value fn = rt.call(rw, loc, "tsllvm_rt_closure", rt.i64(),
                       {code, name, source, arity, ordinary, count});
    for (auto [i, capture] : llvm::enumerate(adaptor.getCaptures())) {
      bool ref = isa<dyn::RefType>(op.getCaptures()[i].getType());
      StringRef setter =
          ref ? "tsllvm_rt_capture_set_ref" : "tsllvm_rt_capture_set_value";
      if (!ref)
        capture = nativeSlotBits(rw, loc, capture, rt);
      rt.call(rw, loc, setter, rt.voidTy(),
              {fn, rt.constI64(rw, loc, i), capture});
    }
    rw.replaceOp(op, fn);
    return success();
  }
};

struct CaptureLowering : RtPattern<dyn::CaptureOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::CaptureOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    bool ref = isa<dyn::RefType>(op.getResult().getType());
    StringRef getter =
        ref ? "tsllvm_rt_capture_ref" : "tsllvm_rt_capture_value";
    Value loaded =
        rt.call(rw, loc, getter, ref ? rt.ptr() : rt.i64(),
                {adaptor.getFunction(), rt.constI64(rw, loc, op.getIndex())});
    Type type = getTypeConverter()->convertType(op.getResult().getType());
    rw.replaceOp(op, fromNativeSlotBits(rw, loc, loaded, type));
    return success();
  }
};

template <typename Op> struct CallLowering : RtPattern<Op> {
  using RtPattern<Op>::RtPattern;
  using RtPattern<Op>::rt;
  using typename RtPattern<Op>::OpAdaptor;
  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    ValueRange args = adaptor.getArgs();
    Value count = rt.constI64(rw, loc, args.size());
    Value data = rt.stackArgs(rw, op, args);
    if (!data)
      return rw.notifyMatchFailure(op, "expected a function body");
    if constexpr (std::is_same_v<Op, dyn::ArrayInvokeOp>) {
      if (rt.elideArrayGuards) {
        rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_array_direct", rt.i64(),
                                 {adaptor.getReceiver(), data, count,
                                  rt.constI64(rw, loc, op.getId())}));
        return success();
      }
    }
    SmallVector<Value> operands{adaptor.getCallee()};
    StringRef name = "tsllvm_rt_call";
    if constexpr (std::is_same_v<Op, dyn::InvokeOp>) {
      name = "tsllvm_rt_invoke";
      operands.push_back(adaptor.getReceiver());
    } else if constexpr (std::is_same_v<Op, dyn::ArrayInvokeOp>) {
      name =
          rt.guardArrayMethods ? "tsllvm_rt_array_invoke" : "tsllvm_rt_invoke";
      operands.push_back(adaptor.getReceiver());
    } else if constexpr (std::is_same_v<Op, dyn::ConstructOp>) {
      name = "tsllvm_rt_construct";
    }
    operands.append({data, count});
    if constexpr (!std::is_same_v<Op, dyn::CallOp>) {
      operands.push_back(rt.bytesPtr(rw, loc, op.getLabel()));
      operands.push_back(rt.constI64(rw, loc, op.getLabel().size()));
    }
    if constexpr (std::is_same_v<Op, dyn::ArrayInvokeOp>) {
      if (rt.guardArrayMethods)
        operands.push_back(rt.constI64(rw, loc, op.getId()));
    }
    rw.replaceOp(op, rt.call(rw, loc, name, rt.i64(), operands));
    return success();
  }
};

struct ArgLowering : RtPattern<dyn::ArgOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::ArgOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_arg", rt.i64(),
                             {adaptor.getArgs(), adaptor.getCount(),
                              rt.constI64(rw, loc, op.getIndex())}));
    return success();
  }
};
