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
      StringRef setter = isa<LLVM::LLVMPointerType>(capture.getType())
                             ? "tsllvm_rt_capture_set_ref"
                             : "tsllvm_rt_capture_set_value";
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
    rw.replaceOp(op, rt.call(rw, loc, getter, ref ? rt.ptr() : rt.i64(),
                             {adaptor.getFunction(),
                              rt.constI64(rw, loc, op.getIndex())}));
    return success();
  }
};

struct CallLowering : RtPattern<dyn::CallOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::CallOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    ValueRange args = adaptor.getArgs();
    Value count = rt.constI64(rw, loc, args.size());
    Value data;
    if (args.empty()) {
      data = LLVM::ZeroOp::create(rw, loc, rt.ptr());
    } else {
      // A fixed-size argument buffer per site and activation. Inserting
      // alloca at the call site would keep growing the stack in loops at -O0.
      auto parent = op->getParentOfType<FunctionOpInterface>();
      if (!parent)
        return rw.notifyMatchFailure(op, "expected a function body");
      {
        OpBuilder::InsertionGuard guard(rw);
        rw.setInsertionPointToStart(&parent.getFunctionBody().front());
        Value size = rt.constI64(rw, loc, args.size());
        data = LLVM::AllocaOp::create(rw, loc, rt.ptr(), rt.i64(), size,
                                      /*alignment=*/8);
      }
      for (auto [i, arg] : llvm::enumerate(args)) {
        Value index = rt.constI64(rw, loc, i);
        Value slot = LLVM::GEPOp::create(rw, loc, rt.ptr(), rt.i64(), data,
                                         ValueRange{index});
        LLVM::StoreOp::create(rw, loc, arg, slot);
      }
    }
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_call", rt.i64(),
                             {adaptor.getCallee(), data, count}));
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
