void populateCommonJSPatterns(const TypeConverter &converter,
                              RewritePatternSet &patterns, Runtime &rt) {
  MLIRContext *ctx = patterns.getContext();
  patterns.add<RuntimeCallLowering<dyn::CommonJSChildOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::CommonJSInstallParentOp>>(converter,
                                                                  ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::CommonJSValidateOp>>(converter, ctx,
                                                             rt);
  patterns.add<RuntimeCallLowering<dyn::CommonJSValidateResolveOp>>(converter,
                                                                    ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::CommonJSMissingOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::CommonJSAsyncModuleOp>>(converter, ctx,
                                                                rt);
  patterns.add<RuntimeCallLowering<dyn::CommonJSPackageErrorOp>>(converter, ctx,
                                                                 rt);
  patterns.add<RuntimeCallLowering<dyn::CommonJSExecutingOp>>(converter, ctx,
                                                              rt);
  patterns.add<RuntimeCallLowering<dyn::CommonJSStageWrapperOp>>(converter, ctx,
                                                                 rt);
  patterns.add<RuntimeCallLowering<dyn::CommonJSTakeWrapperOp>>(converter, ctx,
                                                                rt);
  patterns.add<RuntimeCallLowering<dyn::CommonJSSetExecutingOp>>(converter, ctx,
                                                                 rt);
  patterns.add<RuntimeCallLowering<dyn::CommonJSCycleOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::CommonJSSaveExportsOp>>(converter, ctx,
                                                                rt);
  patterns.add<RuntimeCallLowering<dyn::CommonJSTakeExportsOp>>(converter, ctx,
                                                                rt);
  patterns.add<RuntimeCallLowering<dyn::CommonJSPartialExportsOp>>(converter,
                                                                   ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::CommonJSRestoreExportsOp>>(converter,
                                                                   ctx, rt);
}
