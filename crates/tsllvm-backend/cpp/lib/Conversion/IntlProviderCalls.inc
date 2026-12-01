// These operations pass fixed provider addresses followed by their dyn
// operands.
#define ICU_PROVIDER(name) runtimeCallProvider<decltype(&name)>(#name)
static void addIntlProviderCalls(RewritePatternSet &patterns,
                                 const TypeConverter &converter,
                                 MLIRContext *ctx, Runtime &rt) {
  patterns.add<RuntimeCallLowering<dyn::IntlCanonicalizeLocalesOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_canonicalize_locales",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_locale_canonicalize)});
  patterns.add<RuntimeCallLowering<dyn::IntlCanonicalizerValueOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_canonicalizer_value",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_locale_canonicalize)});
  patterns.add<RuntimeCallLowering<dyn::IntlCollatorAtLocaleOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_collator_at_locale",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_collator_at_locale)});
  patterns.add<RuntimeCallLowering<dyn::IntlCollatorValueOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_collator_value",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_locale_canonicalize),
          ICU_PROVIDER(tsllvm_icu_resolve_collator_options),
          ICU_PROVIDER(tsllvm_icu_collator_at_locale),
          ICU_PROVIDER(tsllvm_icu_collator_describe),
          ICU_PROVIDER(tsllvm_icu_collator_supports_locale)});
  patterns.add<RuntimeCallLowering<dyn::IntlDatePrepareOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_date_prepare",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_date_prime_default_zone)});
  patterns.add<RuntimeCallLowering<dyn::IntlDateAtLocaleOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_date_at_locale",
      ArrayRef<RuntimeCallProvider>{ICU_PROVIDER(tsllvm_icu_date_at_locale)});
  patterns.add<RuntimeCallLowering<dyn::IntlDateZoneOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_date_zone",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_resolve_date_zone)});
  patterns.add<RuntimeCallLowering<dyn::IntlLocaleToStringOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_locale_to_string",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_locale_canonicalize)});
  patterns.add<RuntimeCallLowering<dyn::IntlDateValueOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_date_value",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_locale_canonicalize),
          ICU_PROVIDER(tsllvm_icu_configure_date_locale),
          ICU_PROVIDER(tsllvm_icu_resolve_date_zone),
          ICU_PROVIDER(tsllvm_icu_date_prime_default_zone),
          ICU_PROVIDER(tsllvm_icu_date_with_options),
          ICU_PROVIDER(tsllvm_icu_date_parts),
          ICU_PROVIDER(tsllvm_icu_date_range),
          ICU_PROVIDER(tsllvm_icu_date_describe),
          ICU_PROVIDER(tsllvm_icu_date_supports_locale)});
  patterns.add<RuntimeCallLowering<dyn::IntlDisplayNameOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_display_name",
      ArrayRef<RuntimeCallProvider>{ICU_PROVIDER(tsllvm_icu_display_name)});
  patterns.add<RuntimeCallLowering<dyn::IntlDisplayValueOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_display_value",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_locale_canonicalize),
          ICU_PROVIDER(tsllvm_icu_resolve_display_locale),
          ICU_PROVIDER(tsllvm_icu_display_name),
          ICU_PROVIDER(tsllvm_icu_display_supports_locale),
          ICU_PROVIDER(tsllvm_icu_display_resolved_locale)});
  patterns.add<RuntimeCallLowering<dyn::IntlListResolveLocaleOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_list_resolve_locale",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_locale_canonicalize),
          ICU_PROVIDER(tsllvm_icu_resolve_list_locale)});
  patterns.add<RuntimeCallLowering<dyn::IntlListValueOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_list_value",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_locale_canonicalize),
          ICU_PROVIDER(tsllvm_icu_resolve_list_locale),
          ICU_PROVIDER(tsllvm_icu_list_at_locale),
          ICU_PROVIDER(tsllvm_icu_list_parts_at_locale),
          ICU_PROVIDER(tsllvm_icu_list_supports_locale)});
  patterns.add<RuntimeCallLowering<dyn::IntlLocaleConfigureOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_locale_configure",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_locale_canonicalize),
          ICU_PROVIDER(tsllvm_icu_locale_builder_open),
          ICU_PROVIDER(tsllvm_icu_locale_builder_set),
          ICU_PROVIDER(tsllvm_icu_locale_builder_finish),
          ICU_PROVIDER(tsllvm_icu_locale_builder_close)});
  patterns.add<RuntimeCallLowering<dyn::IntlLocaleValueOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_locale_value",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_locale_canonicalize),
          ICU_PROVIDER(tsllvm_icu_locale_builder_open),
          ICU_PROVIDER(tsllvm_icu_locale_builder_set),
          ICU_PROVIDER(tsllvm_icu_locale_builder_finish),
          ICU_PROVIDER(tsllvm_icu_locale_builder_close),
          ICU_PROVIDER(tsllvm_icu_locale_property),
          ICU_PROVIDER(tsllvm_icu_locale_transform),
          ICU_PROVIDER(tsllvm_icu_locale_text_direction),
          ICU_PROVIDER(tsllvm_icu_locale_week),
          ICU_PROVIDER(tsllvm_icu_locale_values)});
  patterns.add<RuntimeCallLowering<dyn::IntlNumberValueOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_number_value",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_locale_canonicalize),
          ICU_PROVIDER(tsllvm_icu_configure_number_locale),
          ICU_PROVIDER(tsllvm_icu_currency_digits),
          ICU_PROVIDER(tsllvm_icu_number_at_locale),
          ICU_PROVIDER(tsllvm_icu_number_parts_at_locale),
          ICU_PROVIDER(tsllvm_icu_number_range),
          ICU_PROVIDER(tsllvm_icu_numbering_system),
          ICU_PROVIDER(tsllvm_icu_number_supports_locale)});
  patterns.add<RuntimeCallLowering<dyn::IntlPluralAtLocaleOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_plural_at_locale",
      ArrayRef<RuntimeCallProvider>{ICU_PROVIDER(tsllvm_icu_plural_at_locale)});
  patterns.add<RuntimeCallLowering<dyn::IntlPluralRangeOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_plural_range",
      ArrayRef<RuntimeCallProvider>{ICU_PROVIDER(tsllvm_icu_plural_range)});
  patterns.add<RuntimeCallLowering<dyn::IntlPluralValueOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_plural_value",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_locale_canonicalize),
          ICU_PROVIDER(tsllvm_icu_resolve_plural_locale),
          ICU_PROVIDER(tsllvm_icu_plural_at_locale),
          ICU_PROVIDER(tsllvm_icu_plural_range),
          ICU_PROVIDER(tsllvm_icu_plural_categories),
          ICU_PROVIDER(tsllvm_icu_plural_supports_locale)});
  patterns.add<RuntimeCallLowering<dyn::IntlRelativeValueOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_relative_value",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_locale_canonicalize),
          ICU_PROVIDER(tsllvm_icu_resolve_relative_locale),
          ICU_PROVIDER(tsllvm_icu_relative_at_locale),
          ICU_PROVIDER(tsllvm_icu_relative_parts_at_locale),
          ICU_PROVIDER(tsllvm_icu_relative_numbering_system),
          ICU_PROVIDER(tsllvm_icu_relative_supports_locale)});
  patterns.add<RuntimeCallLowering<dyn::IntlSegmentContainingOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_segment_containing",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_segment_containing)});
  patterns.add<RuntimeCallLowering<dyn::IntlSegmenterValueOp>>(
      converter, ctx, rt, "tsllvm_rt_intl_segmenter_value",
      ArrayRef<RuntimeCallProvider>{
          ICU_PROVIDER(tsllvm_icu_locale_canonicalize),
          ICU_PROVIDER(tsllvm_icu_resolve_segmenter_locale),
          ICU_PROVIDER(tsllvm_icu_segment_containing),
          ICU_PROVIDER(tsllvm_icu_segmenter_supports_locale),
          ICU_PROVIDER(tsllvm_icu_segment_iterator_open),
          ICU_PROVIDER(tsllvm_icu_segment_iterator_next),
          ICU_PROVIDER(tsllvm_icu_segment_iterator_close)});
}
#undef ICU_PROVIDER
