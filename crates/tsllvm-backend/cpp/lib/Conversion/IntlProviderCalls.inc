// These operations pass fixed provider addresses followed by their dyn
// operands.
void populateIntlProviderPatterns(const TypeConverter &converter,
                                  RewritePatternSet &patterns, Runtime &rt) {
  MLIRContext *ctx = patterns.getContext();
  patterns.add<RuntimeCallLowering<dyn::IntlCanonicalizeLocalesOp>>(converter,
                                                                    ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IntlCanonicalizerValueOp>>(converter,
                                                                   ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IntlCollatorAtLocaleOp>>(converter, ctx,
                                                                 rt);
  patterns.add<RuntimeCallLowering<dyn::IntlCollatorValueOp>>(converter, ctx,
                                                              rt);
  patterns.add<RuntimeCallLowering<dyn::IntlDatePrepareOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IntlDateAtLocaleOp>>(converter, ctx,
                                                             rt);
  patterns.add<RuntimeCallLowering<dyn::IntlDateZoneOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IntlLocaleToStringOp>>(converter, ctx,
                                                               rt);
  patterns.add<RuntimeCallLowering<dyn::IntlDateValueOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IntlDisplayNameOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IntlDisplayValueOp>>(converter, ctx,
                                                             rt);
  patterns.add<RuntimeCallLowering<dyn::IntlListResolveLocaleOp>>(converter,
                                                                  ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IntlListValueOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IntlLocaleConfigureOp>>(converter, ctx,
                                                                rt);
  patterns.add<RuntimeCallLowering<dyn::IntlLocaleValueOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IntlNumberValueOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IntlPluralAtLocaleOp>>(converter, ctx,
                                                               rt);
  patterns.add<RuntimeCallLowering<dyn::IntlPluralRangeOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IntlPluralValueOp>>(converter, ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IntlRelativeValueOp>>(converter, ctx,
                                                              rt);
  patterns.add<RuntimeCallLowering<dyn::IntlSegmentContainingOp>>(converter,
                                                                  ctx, rt);
  patterns.add<RuntimeCallLowering<dyn::IntlSegmenterValueOp>>(converter, ctx,
                                                               rt);
}
