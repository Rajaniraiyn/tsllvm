namespace {

template <typename Op> struct ModuleEvaluationLowering : RtPattern<Op> {
  using RtPattern<Op>::RtPattern;
  using typename RtPattern<Op>::OpAdaptor;

  LogicalResult matchAndRewrite(Op op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Runtime &rt = this->rt;
    Location loc = op.getLoc();
    auto number = [&](uint64_t value) { return rt.constI64(rw, loc, value); };
    auto address = [&](FlatSymbolRefAttr symbol) {
      return LLVM::AddressOfOp::create(rw, loc, rt.ptr(), symbol);
    };
    if constexpr (std::is_same_v<Op, dyn::ModuleAllocateOp>) {
      rt.call(rw, loc, "tsllvm_rt_module_allocate", rt.voidTy(),
              {number(op.getCount())});
    } else if constexpr (std::is_same_v<Op, dyn::ModuleDefineOp>) {
      rt.call(rw, loc, "tsllvm_rt_module_define", rt.voidTy(),
              {number(op.getId()), address(op.getBodyAttr()),
               address(op.getPrepareAttr()), number(op.getTla()),
               number(op.getCommonjs()), number(op.getCount())});
    } else if constexpr (std::is_same_v<Op, dyn::ModuleEdgeOp>) {
      rt.call(rw, loc, "tsllvm_rt_module_edge", rt.voidTy(),
              {number(op.getId()), number(op.getIndex()),
               number(op.getDependency())});
    } else if constexpr (std::is_same_v<Op, dyn::ModuleEntryOp>) {
      rt.call(rw, loc, "tsllvm_rt_module_entry", rt.voidTy(),
              {number(op.getId())});
    } else if constexpr (std::is_same_v<Op, dyn::ModuleAwaitLocationOp>) {
      StringRef warning = op.getWarning();
      rt.call(rw, loc, "tsllvm_rt_module_await_location", rt.voidTy(),
              {number(op.getId()), rt.bytesPtr(rw, loc, warning),
               number(warning.size())});
    } else if constexpr (std::is_same_v<Op, dyn::ModuleEvaluateOp>) {
      rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_module_evaluate", rt.i64(),
                               {number(op.getId())}));
      return success();
    } else if constexpr (std::is_same_v<Op, dyn::ModuleRequireOp>) {
      Value origin = adaptor.getOrigin();
      if (!origin)
        origin = number(rt.immediate(TSV_IMM_UNDEFINED));
      rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_module_require", rt.i64(),
                               {number(op.getId()),
                                number(op.getAsynchronous()), origin}));
      return success();
    } else if constexpr (std::is_same_v<Op, dyn::ModuleEvaluatingOp>) {
      rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_module_evaluating", rt.i64(),
                               {number(op.getId())}));
      return success();
    } else if constexpr (std::is_same_v<Op, dyn::ModuleRequireOriginOp>) {
      rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_module_require_origin",
                               rt.i64(), {number(op.getId())}));
      return success();
    } else if constexpr (std::is_same_v<Op, dyn::ModuleImportOp>) {
      rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_module_import", rt.i64(),
                               {number(op.getId()), address(op.getLoaderAttr()),
                                address(op.getNamespaceEntryAttr()),
                                number(op.getDepth())}));
      return success();
    }
    rw.eraseOp(op);
    return success();
  }
};

} // namespace

void populateModuleEvaluationPatterns(const TypeConverter &converter,
                                      RewritePatternSet &patterns,
                                      Runtime &rt) {
  MLIRContext *ctx = patterns.getContext();
  patterns.add<ModuleEvaluationLowering<dyn::ModuleAllocateOp>,
               ModuleEvaluationLowering<dyn::ModuleDefineOp>,
               ModuleEvaluationLowering<dyn::ModuleEdgeOp>,
               ModuleEvaluationLowering<dyn::ModuleEntryOp>,
               ModuleEvaluationLowering<dyn::ModuleEvaluateOp>,
               ModuleEvaluationLowering<dyn::ModuleAwaitLocationOp>,
               ModuleEvaluationLowering<dyn::ModuleRequireOp>,
               ModuleEvaluationLowering<dyn::ModuleEvaluatingOp>,
               ModuleEvaluationLowering<dyn::ModuleRequireOriginOp>,
               ModuleEvaluationLowering<dyn::ModuleImportOp>>(converter, ctx,
                                                              rt);
}
