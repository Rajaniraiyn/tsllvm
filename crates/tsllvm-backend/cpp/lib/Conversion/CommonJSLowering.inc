static void addCommonJSLowering(RewritePatternSet &patterns,
                                const TypeConverter &converter,
                                MLIRContext *ctx, Runtime &rt) {
  patterns.add<RuntimeCallLowering<dyn::CommonJSChildOp,
                                   &dyn::CommonJSChildOp::getMode>>(
      converter, ctx, rt, "tsllvm_rt_cjs_child");
  patterns.add<RuntimeCallLowering<dyn::CommonJSInstallParentOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_install_parent");
  patterns.add<RuntimeCallLowering<dyn::CommonJSValidateOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_validate");
  patterns.add<RuntimeCallLowering<dyn::CommonJSValidateResolveOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_validate_resolve");
  patterns.add<RuntimeCallLowering<dyn::CommonJSMissingOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_missing");
  patterns.add<RuntimeCallLowering<dyn::CommonJSAsyncModuleOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_async_module");
  patterns.add<RuntimeCallLowering<dyn::CommonJSPackageErrorOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_package_error");
  patterns.add<RuntimeCallLowering<dyn::CommonJSExecutingOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_executing");
  patterns.add<RuntimeCallLowering<dyn::CommonJSStageWrapperOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_stage_wrapper");
  patterns.add<RuntimeCallLowering<dyn::CommonJSTakeWrapperOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_take_wrapper");
  patterns.add<RuntimeCallLowering<dyn::CommonJSSetExecutingOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_set_executing");
  patterns.add<RuntimeCallLowering<dyn::CommonJSCycleOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_cycle");
  patterns.add<RuntimeCallLowering<dyn::CommonJSSaveExportsOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_save_exports");
  patterns.add<RuntimeCallLowering<dyn::CommonJSTakeExportsOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_take_exports");
  patterns.add<RuntimeCallLowering<dyn::CommonJSPartialExportsOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_partial_exports");
  patterns.add<RuntimeCallLowering<dyn::CommonJSRestoreExportsOp>>(
      converter, ctx, rt, "tsllvm_rt_cjs_restore_exports");
}
