// Included by Backend.cpp after ProgramReachability.inc. Runtime-native
// normalization has no locale data, but its Unicode tables are linked only
// when a lookup or reflection can expose String.prototype.normalize.
static bool programMayObserveNormalization(mlir::ModuleOp module) {
  using namespace mlir;
  using namespace tsllvm::dyn;
  auto seesPrototype = [](llvm::StringRef name) {
    return name == "String" || name == "Object" || name == "Reflect" ||
           name == "Proxy" || name == "global" || name == "globalThis";
  };
  auto inspectKey = [](Value key) {
    if (auto literal = key.getDefiningOp<StringOp>()) {
      auto name = literal.getValue();
      return name == "normalize" || name == "constructor";
    }
    return !key.getDefiningOp<NumberOp>();
  };
  auto seesIntrinsic = [](uint64_t id) {
    auto binding = realmBindingForIntrinsic(id);
    return binding < 0 || binding == TSLLVM_REALM_Object ||
           binding == TSLLVM_REALM_Reflect || binding == TSLLVM_REALM_Proxy ||
           binding == TSLLVM_REALM_String;
  };
  return module
      .walk([&](Operation *op) {
        bool observed = false;
        if (auto key = dyn_cast<ObjectGetOp>(op))
          observed = inspectKey(key.getRight());
        else if (auto key = dyn_cast<ObjectHasOp>(op))
          observed = inspectKey(key.getRight());
        else if (auto get = dyn_cast<RealmGetOp>(op))
          observed = seesPrototype(get.getName());
        else if (auto call = dyn_cast<IntrinsicCallOp>(op))
          observed = seesIntrinsic(call.getId());
        else if (auto value = dyn_cast<IntrinsicValueOp>(op))
          observed = seesIntrinsic(value.getId());
        else if (auto function = dyn_cast<func::FuncOp>(op))
          observed = function.isExternal();
        else
          observed = isa<RealmGlobalOp, SloppyReceiverOp, SuperGetOp>(op) ||
                     isa<LLVM::LLVMDialect>(op->getDialect());
        return observed ? WalkResult::interrupt() : WalkResult::advance();
      })
      .wasInterrupted();
}

// The provider entry points are external LLVM functions addressed by native
// Intl lowering. Query the final uses after internalization and dead-code
// elimination so disconnected code does not select a service data package.
static unsigned programIntlRequirements(const llvm::Module &module) {
  static constexpr struct {
    const char *symbol;
    unsigned requirement;
  } providers[] = {
      {"tsllvm_icu_locale_canonicalize", 2},
      {"tsllvm_icu_locale_property", 2},
      {"tsllvm_icu_locale_transform", 2},
      {"tsllvm_icu_locale_case", 2},
      {"tsllvm_icu_number_en_us", 4},
      {"tsllvm_icu_number_with_skeleton_en_us", 4},
      {"tsllvm_icu_number_parts_en_us", 4},
      {"tsllvm_icu_collator_en_us", 8},
      {"tsllvm_icu_date_prime_default_zone", 16},
      {"tsllvm_icu_resolve_date_zone", 16},
      {"tsllvm_icu_date_en_us", 16},
      {"tsllvm_icu_date_with_skeleton_en_us", 16},
      {"tsllvm_icu_date_with_styles_en_us", 16},
      {"tsllvm_icu_date_method_en_us", 16},
      {"tsllvm_icu_plural_en_us", 32},
      {"tsllvm_icu_relative_en_us", 64},
      {"tsllvm_icu_relative_parts_en_us", 64},
      {"tsllvm_icu_resolve_number_locale", 128},
      {"tsllvm_icu_configure_number_locale", 128},
      {"tsllvm_icu_currency_digits", 128},
      {"tsllvm_icu_numbering_system", 128},
      {"tsllvm_icu_number_at_locale", 128},
      {"tsllvm_icu_number_parts_at_locale", 128},
      {"tsllvm_icu_number_range", 128},
      {"tsllvm_icu_number_supports_locale", 128},
      {"tsllvm_icu_segment_containing_en_us", 256},
      {"tsllvm_icu_list_en_us", 512},
      {"tsllvm_icu_list_parts_en_us", 512},
      {"tsllvm_icu_display_name_en_us", 1024},
      {"tsllvm_icu_resolve_collator_locale", 2048},
      {"tsllvm_icu_resolve_collator_options", 2048},
      {"tsllvm_icu_collator_at_locale", 2048},
      {"tsllvm_icu_collator_describe", 2048},
      {"tsllvm_icu_collator_supports_locale", 2048},
      {"tsllvm_icu_resolve_date_locale", 4096},
      {"tsllvm_icu_configure_date_locale", 4096},
      {"tsllvm_icu_date_with_options", 4096},
      {"tsllvm_icu_date_parts", 4096},
      {"tsllvm_icu_date_range", 4096},
      {"tsllvm_icu_date_describe", 4096},
      {"tsllvm_icu_date_at_locale", 4096},
      {"tsllvm_icu_date_method_at_locale", 4096},
      {"tsllvm_icu_date_supports_locale", 4096},
      {"tsllvm_icu_resolve_list_locale", 8192},
      {"tsllvm_icu_list_supports_locale", 8192},
      {"tsllvm_icu_list_at_locale", 8192},
      {"tsllvm_icu_list_parts_at_locale", 8192},
      {"tsllvm_icu_locale_week", 16384},
      {"tsllvm_icu_resolve_relative_locale", 32768},
      {"tsllvm_icu_relative_supports_locale", 32768},
      {"tsllvm_icu_relative_at_locale", 32768},
      {"tsllvm_icu_relative_parts_at_locale", 32768},
      {"tsllvm_icu_relative_numbering_system", 32768},
      {"tsllvm_icu_resolve_plural_locale", 65536},
      {"tsllvm_icu_plural_supports_locale", 65536},
      {"tsllvm_icu_plural_at_locale", 65536},
      {"tsllvm_icu_plural_range", 65536},
      {"tsllvm_icu_plural_categories", 65536},
      {"tsllvm_icu_resolve_segmenter_locale", 131072},
      {"tsllvm_icu_segment_containing", 131072},
      {"tsllvm_icu_segmenter_supports_locale", 131072},
      {"tsllvm_icu_segment_iterator_open", 131072},
      {"tsllvm_icu_segment_iterator_next", 131072},
      {"tsllvm_icu_segment_iterator_close", 131072},
      {"tsllvm_icu_resolve_display_locale", 262144},
      {"tsllvm_icu_display_name", 262144},
      {"tsllvm_icu_display_supports_locale", 262144},
      {"tsllvm_icu_display_resolved_locale", 262144},
      {"tsllvm_icu_locale_values", 524288},
  };
  unsigned requirements = 0;
  for (const auto &provider : providers)
    if (const auto *entry = module.getFunction(provider.symbol);
        entry && !entry->use_empty())
      requirements |= provider.requirement;
  return requirements;
}
