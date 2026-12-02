// A self-contained entry with these operations cannot obtain an alias to an
// intrinsic holder. A checked method reference can therefore skip both the
// property lookup and the callable identity test.
bool canElideArrayGuards(ModuleOp module) {
  auto &body = module.getBody()->getOperations();
  if (!llvm::hasSingleElement(body))
    return false;
  auto main = dyn_cast<func::FuncOp>(&body.front());
  if (!main || main.getSymName() != "tsjs_main" || main.isExternal() ||
      main.getFunctionType().getNumInputs() != 0)
    return false;

  static constexpr llvm::StringLiteral names[] = {
#define ARRAY_METHOD(owner, name, arity, entry, effects) #name,
#include "tsllvm_intrinsics.def"
  };
  bool found = false;
  WalkResult result = main.walk([&](Operation *op) {
    if (auto access = dyn_cast<dyn::ArrayMethodOp>(op)) {
      auto key = access.getKey().getDefiningOp<dyn::StringOp>();
      uint64_t id = access.getId();
      if (!key || id >= std::size(names) || key.getValue() != names[id] ||
          !access.getReceiver().getDefiningOp<dyn::ArrayNewOp>())
        return WalkResult::interrupt();
      for (Operation *user : access->getUsers()) {
        if (isa<dyn::IsExceptionOp>(user))
          continue;
        auto call = dyn_cast<dyn::ArrayInvokeOp>(user);
        if (!call || call.getCallee() != access.getResult() ||
            call.getId() != id || call.getReceiver() != access.getReceiver())
          return WalkResult::interrupt();
        if (llvm::is_contained(call.getArgs(), access.getResult()))
          return WalkResult::interrupt();
      }
      found = true;
      return WalkResult::advance();
    }
    if (auto call = dyn_cast<dyn::ArrayInvokeOp>(op))
      return call.getCallee().getDefiningOp<dyn::ArrayMethodOp>()
                 ? WalkResult::advance()
                 : WalkResult::interrupt();
    if (isa<func::FuncOp, func::ReturnOp, cf::BranchOp, cf::CondBranchOp,
            dyn::ArrayNewOp, dyn::ArrayAppendOp, dyn::ArrayElideOp,
            dyn::UndefinedOp, dyn::NullOp, dyn::BoolOp, dyn::NumberOp,
            dyn::StringOp, dyn::PrintOp, dyn::ConsoleStatusOp,
            dyn::IsExceptionOp, dyn::ReportExceptionOp>(op))
      return WalkResult::advance();
    return WalkResult::interrupt();
  });
  return found && !result.wasInterrupted();
}

namespace {

struct ArrayMethodLowering : RtPattern<dyn::ArrayMethodOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::ArrayMethodOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    if (rt.options.elideArrayGuards) {
      rw.replaceOp(op, rt.constI64(rw, loc, rt.immediate(TSV_IMM_UNDEFINED)));
      return success();
    }
    SmallVector<Value> operands{adaptor.getReceiver(), adaptor.getKey()};
    if (rt.options.guardArrayMethods)
      operands.push_back(rt.constI64(rw, loc, op.getId()));
    operands.push_back(rt.cacheSlot(rw, loc));
    StringRef entry = rt.options.guardArrayMethods ? "tsllvm_rt_array_method"
                                                   : "tsllvm_rt_object_get";
    rw.replaceOp(op, rt.call(rw, loc, entry, rt.i64(), operands));
    return success();
  }
};

struct ArraySpreadLowering : RtPattern<dyn::ArraySpreadOp> {
  using RtPattern::RtPattern;
  LogicalResult matchAndRewrite(dyn::ArraySpreadOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    StringRef message = op.getMessage();
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_array_spread", rt.i64(),
                             {adaptor.getTarget(), adaptor.getSource(),
                              rt.bytesPtr(rw, loc, message),
                              rt.constI64(rw, loc, message.size())}));
    return success();
  }
};

} // namespace

void populateArrayPatterns(const TypeConverter &converter,
                           RewritePatternSet &patterns, Runtime &rt) {
  MLIRContext *ctx = patterns.getContext();
  patterns.add<ArrayMethodLowering, CallLowering<dyn::ArrayInvokeOp>>(converter,
                                                                      ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::ArrayNewOp>>(converter, ctx, rt,
                                                     "tsllvm_rt_array_new");
  patterns.add<RuntimeCallLowering<dyn::ArrayConstructorOp>>(
      converter, ctx, rt, "tsllvm_rt_array_constructor");
  patterns.add<RuntimeCallLowering<dyn::ArrayAppendOp>>(
      converter, ctx, rt, "tsllvm_rt_array_append");
  patterns.add<RuntimeCallLowering<dyn::ArrayElideOp>>(converter, ctx, rt,
                                                       "tsllvm_rt_array_elide");
  patterns.add<ArraySpreadLowering>(converter, ctx, rt);
}
