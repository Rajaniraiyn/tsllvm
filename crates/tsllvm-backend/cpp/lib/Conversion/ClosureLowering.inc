// Included by DynToLLVM.cpp after the shared runtime ABI helpers.

namespace {

struct CellLowering : RtPattern<dyn::CellOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::CellOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    rw.replaceOp(op,
                 rt.call(rw, loc, "tsllvm_rt_cell", {adaptor.getInitial()}));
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
    Value fn = rt.call(rw, loc, "tsllvm_rt_closure",
                       {code, name, source, arity, ordinary, count});
    for (auto [i, capture] : llvm::enumerate(adaptor.getCaptures())) {
      Value index = rt.constI64(rw, loc, i);
      if (isa<dyn::RefType>(op.getCaptures()[i].getType()))
        rt.call(rw, loc, "tsllvm_rt_capture_set_ref", {fn, index, capture});
      else
        rt.call(rw, loc, "tsllvm_rt_capture_set_value",
                {fn, index, nativeSlotBits(rw, loc, capture, rt)});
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
    Value fn = adaptor.getFunction();
    Value index = rt.constI64(rw, loc, op.getIndex());
    Value loaded =
        isa<dyn::RefType>(op.getResult().getType())
            ? rt.call(rw, loc, "tsllvm_rt_capture_ref", {fn, index})
            : rt.call(rw, loc, "tsllvm_rt_capture_value", {fn, index});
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
      if (rt.options.elideArrayGuards) {
        rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_array_direct",
                                 {adaptor.getReceiver(), data, count,
                                  rt.constI64(rw, loc, op.getId())}));
        return success();
      }
    }
    SmallVector<Value> operands{adaptor.getCallee()};
    StringRef name = "tsllvm_rt_call";
    if constexpr (std::is_same_v<Op, dyn::InvokeOp>) {
      if (auto entry = rt.knownClosureCalls.lookup(op)) {
        Value code = LLVM::AddressOfOp::create(rw, loc, rt.ptr(), entry);
        rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_invoke_known",
                                 {adaptor.getCallee(), adaptor.getReceiver(),
                                  data, count, code}));
        return success();
      }
      if (rt.heapGeneratorInvokes.contains(op))
        name = "tsllvm_rt_invoke_generator_resume";
      else
        name = rt.options.inlineInvoke ? "tsllvm_rt_invoke_inline"
                                       : "tsllvm_rt_invoke";
      operands.push_back(adaptor.getReceiver());
    } else if constexpr (std::is_same_v<Op, dyn::ArrayInvokeOp>) {
      name = rt.options.guardArrayMethods ? "tsllvm_rt_array_invoke"
                                          : "tsllvm_rt_invoke";
      operands.push_back(adaptor.getReceiver());
    } else if constexpr (std::is_same_v<Op, dyn::ConstructOp>) {
      name = "tsllvm_rt_construct";
    }
    operands.append({data, count});
    if constexpr (!std::is_same_v<Op, dyn::CallOp>)
      appendRuntimeAttribute(rt, rw, loc, operands, op.getLabel());
    if constexpr (std::is_same_v<Op, dyn::ArrayInvokeOp>) {
      if (rt.options.guardArrayMethods)
        operands.push_back(rt.constI64(rw, loc, op.getId()));
    }
    rw.replaceOp(op, rt.call(rw, loc, name, operands));
    return success();
  }
};

#include "ArgumentLowering.inc"

} // namespace

void populateClosurePatterns(const TypeConverter &converter,
                             RewritePatternSet &patterns, Runtime &rt) {
  patterns.add<CellLowering, ClosureLowering, CaptureLowering,
               CallLowering<dyn::CallOp>, CallLowering<dyn::InvokeOp>,
               CallLowering<dyn::ConstructOp>, ArgLowering>(
      converter, patterns.getContext(), rt);
}
