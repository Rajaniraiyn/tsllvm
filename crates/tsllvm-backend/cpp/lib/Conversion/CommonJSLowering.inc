struct CommonJSChildLowering : RtPattern<dyn::CommonJSChildOp> {
  using RtPattern::RtPattern;

  LogicalResult matchAndRewrite(dyn::CommonJSChildOp op, OpAdaptor adaptor,
                                ConversionPatternRewriter &rw) const override {
    Location loc = op.getLoc();
    rw.replaceOp(op, rt.call(rw, loc, "tsllvm_rt_cjs_child", rt.i64(),
                             {adaptor.getParent(), adaptor.getChild(),
                              rt.constI64(rw, loc, op.getMode())}));
    return success();
  }
};

static void addCommonJSLowering(RewritePatternSet &patterns,
                                const TypeConverter &converter,
                                MLIRContext *ctx, Runtime &rt) {
  patterns.add<CommonJSChildLowering>(converter, ctx, rt);
  patterns.add<ObjectLowering<dyn::CommonJSInstallParentOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_install_parent");
  patterns.add<ObjectLowering<dyn::CommonJSValidateOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_validate");
  patterns.add<ObjectLowering<dyn::CommonJSValidateResolveOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_validate_resolve");
  patterns.add<ObjectLowering<dyn::CommonJSMissingOp>>(converter, ctx, rt,
                                                       "tsllvm_rt_cjs_missing");
  patterns.add<ObjectLowering<dyn::CommonJSAsyncModuleOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_async_module");
  patterns.add<ObjectLowering<dyn::CommonJSPathNotExportedOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_path_not_exported");
  patterns.add<ObjectLowering<dyn::CommonJSExecutingOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_executing");
  patterns.add<ObjectLowering<dyn::CommonJSStageWrapperOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_stage_wrapper");
  patterns.add<ObjectLowering<dyn::CommonJSTakeWrapperOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_take_wrapper");
  patterns.add<ObjectLowering<dyn::CommonJSSetExecutingOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_set_executing");
  patterns.add<ObjectLowering<dyn::CommonJSCycleOp>>(converter, ctx, rt,
                                                     "tsllvm_rt_cjs_cycle");
  patterns.add<ObjectLowering<dyn::CommonJSSaveExportsOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_save_exports");
  patterns.add<ObjectLowering<dyn::CommonJSTakeExportsOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_take_exports");
  patterns.add<ObjectLowering<dyn::CommonJSPartialExportsOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_partial_exports");
  patterns.add<ObjectLowering<dyn::CommonJSRestoreExportsOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_restore_exports");
}
