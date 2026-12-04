// Entries called by Dyn-to-LLVM lowering, including dynamically selected
// built-in, operator and RegExp entries. LLVM declarations retain the
// attributes the lowering applies, while C declarations check the runtime ABI.
class RuntimeType<string cType, string llvmType> {
  string CType = cType;
  string LLVMType = llvmType;
}

class RuntimeEntry<RuntimeType result, list<RuntimeType> parameters,
                   list<string> cAttributes = [],
                   list<string> llvmAttributes = []> {
  RuntimeType Result = result;
  list<RuntimeType> Parameters = parameters;
  list<string> CAttributes = cAttributes;
  list<string> LLVMAttributes = llvmAttributes;
}

class RuntimePattern<RuntimeEntry entry, string attribute = "",
                     list<string> providers = []> {
  RuntimeEntry Entry = entry;
  string Attribute = attribute;
  list<string> Providers = providers;
}

// The decimal parser policy consumes the existing runtime link-feature bit.
class DecimalParserChoice<string spelling, string description> {
  string Spelling = spelling;
  string Description = description;
}
def Auto : DecimalParserChoice<"auto", "Select from parsing demand">;
def Scalar : DecimalParserChoice<"scalar", "Use the compact libc converter">;
def FastFloat : DecimalParserChoice<"fast-float", "Retain the UTF-16 provider">;

def ABI_char_Ptr_Ptr : RuntimeType<"char **", "Ptr">;
def ABI_const_char_Ptr : RuntimeType<"const char *", "Ptr">;
def ABI_const_tsresume_frame_Ptr : RuntimeType<"const tsresume_frame *", "Ptr">;
def ABI_const_tsstr_Ptr : RuntimeType<"const tsstr *", "Ptr">;
def ABI_const_tsv_Nullable_Ptr : RuntimeType<"const tsv * _Nullable", "Ptr">;
def ABI_const_tsv_Ptr : RuntimeType<"const tsv *", "Ptr">;
def ABI_const_uint64_t_Ptr : RuntimeType<"const uint64_t *", "Ptr">;
def ABI_const_uint8_t_Ptr : RuntimeType<"const uint8_t *", "Ptr">;
def ABI_const_uint8_t_Nullable_Ptr : RuntimeType<"const uint8_t * _Nullable", "Ptr">;
def ABI_double : RuntimeType<"double", "F64">;
def ABI_int32_t : RuntimeType<"int32_t", "I32">;
def ABI_int64_t : RuntimeType<"int64_t", "Word">;
def ABI_intl_canonicalizer : RuntimeType<"intl_canonicalizer", "Ptr">;
def ABI_intl_collator_describer : RuntimeType<"intl_collator_describer", "Ptr">;
def ABI_intl_collator_resolver : RuntimeType<"intl_collator_resolver", "Ptr">;
def ABI_intl_compare_at_locale_fn : RuntimeType<"intl_compare_at_locale_fn", "Ptr">;
def ABI_intl_compare_fn : RuntimeType<"intl_compare_fn", "Ptr">;
def ABI_intl_currency_digits : RuntimeType<"intl_currency_digits", "Ptr">;
def ABI_intl_date_configured_format : RuntimeType<"intl_date_configured_format", "Ptr">;
def ABI_intl_date_format_fn : RuntimeType<"intl_date_format_fn", "Ptr">;
def ABI_intl_date_locale_config : RuntimeType<"intl_date_locale_config", "Ptr">;
def ABI_intl_date_locale_format_fn : RuntimeType<"intl_date_locale_format_fn", "Ptr">;
def ABI_intl_date_locale_method_fn : RuntimeType<"intl_date_locale_method_fn", "Ptr">;
def ABI_intl_date_method_fn : RuntimeType<"intl_date_method_fn", "Ptr">;
def ABI_intl_date_prepare_fn : RuntimeType<"intl_date_prepare_fn", "Ptr">;
def ABI_intl_date_skeleton_fn : RuntimeType<"intl_date_skeleton_fn", "Ptr">;
def ABI_intl_date_styles_fn : RuntimeType<"intl_date_styles_fn", "Ptr">;
def ABI_intl_date_zone_fn : RuntimeType<"intl_date_zone_fn", "Ptr">;
def ABI_intl_default_number_format : RuntimeType<"intl_default_number_format", "Ptr">;
def ABI_intl_display_describe_fn : RuntimeType<"intl_display_describe_fn", "Ptr">;
def ABI_intl_display_lookup_fn : RuntimeType<"intl_display_lookup_fn", "Ptr">;
def ABI_intl_display_lookup_locale_fn : RuntimeType<"intl_display_lookup_locale_fn", "Ptr">;
def ABI_intl_list_format_at_locale_fn : RuntimeType<"intl_list_format_at_locale_fn", "Ptr">;
def ABI_intl_list_format_fn : RuntimeType<"intl_list_format_fn", "Ptr">;
def ABI_intl_list_parts_at_locale_fn : RuntimeType<"intl_list_parts_at_locale_fn", "Ptr">;
def ABI_intl_list_parts_fn : RuntimeType<"intl_list_parts_fn", "Ptr">;
def ABI_intl_locale_builder_close : RuntimeType<"intl_locale_builder_close", "Ptr">;
def ABI_intl_locale_builder_finish : RuntimeType<"intl_locale_builder_finish", "Ptr">;
def ABI_intl_locale_builder_open : RuntimeType<"intl_locale_builder_open", "Ptr">;
def ABI_intl_locale_builder_set : RuntimeType<"intl_locale_builder_set", "Ptr">;
def ABI_intl_locale_getter : RuntimeType<"intl_locale_getter", "Ptr">;
def ABI_intl_locale_resolver : RuntimeType<"intl_locale_resolver", "Ptr">;
def ABI_intl_locale_support : RuntimeType<"intl_locale_support", "Ptr">;
def ABI_intl_locale_text_direction : RuntimeType<"intl_locale_text_direction", "Ptr">;
def ABI_intl_locale_transform : RuntimeType<"intl_locale_transform", "Ptr">;
def ABI_intl_locale_values_fn : RuntimeType<"intl_locale_values_fn", "Ptr">;
def ABI_intl_locale_week : RuntimeType<"intl_locale_week", "Ptr">;
def ABI_intl_localized_number_format : RuntimeType<"intl_localized_number_format", "Ptr">;
def ABI_intl_number_locale_config : RuntimeType<"intl_number_locale_config", "Ptr">;
def ABI_intl_number_locale_parts_fn : RuntimeType<"intl_number_locale_parts_fn", "Ptr">;
def ABI_intl_number_parts_fn : RuntimeType<"intl_number_parts_fn", "Ptr">;
def ABI_intl_number_skeleton_format : RuntimeType<"intl_number_skeleton_format", "Ptr">;
def ABI_intl_numbering_system : RuntimeType<"intl_numbering_system", "Ptr">;
def ABI_intl_plural_categories_fn : RuntimeType<"intl_plural_categories_fn", "Ptr">;
def ABI_intl_plural_range_fn : RuntimeType<"intl_plural_range_fn", "Ptr">;
def ABI_intl_plural_select_at_locale_fn : RuntimeType<"intl_plural_select_at_locale_fn", "Ptr">;
def ABI_intl_plural_select_fn : RuntimeType<"intl_plural_select_fn", "Ptr">;
def ABI_intl_relative_format_fn : RuntimeType<"intl_relative_format_fn", "Ptr">;
def ABI_intl_relative_locale_format_fn : RuntimeType<"intl_relative_locale_format_fn", "Ptr">;
def ABI_intl_relative_locale_parts_fn : RuntimeType<"intl_relative_locale_parts_fn", "Ptr">;
def ABI_intl_relative_locale_resolver : RuntimeType<"intl_relative_locale_resolver", "Ptr">;
def ABI_intl_relative_numbering : RuntimeType<"intl_relative_numbering", "Ptr">;
def ABI_intl_relative_parts_fn : RuntimeType<"intl_relative_parts_fn", "Ptr">;
def ABI_intl_segment_close_fn : RuntimeType<"intl_segment_close_fn", "Ptr">;
def ABI_intl_segment_find_fn : RuntimeType<"intl_segment_find_fn", "Ptr">;
def ABI_intl_segment_find_locale_fn : RuntimeType<"intl_segment_find_locale_fn", "Ptr">;
def ABI_intl_segment_next_fn : RuntimeType<"intl_segment_next_fn", "Ptr">;
def ABI_intl_segment_open_fn : RuntimeType<"intl_segment_open_fn", "Ptr">;
def ABI_rx_matcher : RuntimeType<"rx_matcher", "Ptr">;
def ABI_rx_state_Ptr : RuntimeType<"rx_state *", "Ptr">;
def ABI_tsasync_disposal_Ptr : RuntimeType<"tsasync_disposal *", "Ptr">;
def ABI_tsasync_iterator_Ptr : RuntimeType<"tsasync_iterator *", "Ptr">;
def ABI_tscell_Nonnull_Ptr : RuntimeType<"tscell * _Nonnull", "Ptr">;
def ABI_tscell_Nullable_Ptr : RuntimeType<"tscell * _Nullable", "Ptr">;
def ABI_tscode : RuntimeType<"tscode", "Ptr">;
def ABI_tscode_Nonnull : RuntimeType<"tscode _Nonnull", "Ptr">;
def ABI_tsdisposable_resource_Ptr_Ptr : RuntimeType<"tsdisposable_resource **", "Ptr">;
def ABI_tsforin_Ptr : RuntimeType<"tsforin *", "Ptr">;
def ABI_tsheap_frame_roots_Ptr : RuntimeType<"tsheap_frame_roots *", "Ptr">;
def ABI_tsiterator_record_Ptr : RuntimeType<"tsiterator_record *", "Ptr">;
def ABI_tsliteral_read_cache_Ptr : RuntimeType<"tsliteral_read_cache *", "Ptr">;
def ABI_tsllvm_icu_date_describe_fn : RuntimeType<"tsllvm_icu_date_describe_fn", "Ptr">;
def ABI_tsllvm_icu_date_parts_fn : RuntimeType<"tsllvm_icu_date_parts_fn", "Ptr">;
def ABI_tsllvm_icu_date_range_fn : RuntimeType<"tsllvm_icu_date_range_fn", "Ptr">;
def ABI_tsllvm_icu_number_range_fn : RuntimeType<"tsllvm_icu_number_range_fn", "Ptr">;
def ABI_tsmodule_entry : RuntimeType<"tsmodule_entry", "Ptr">;
def ABI_tsnamespace_reader_Nullable : RuntimeType<"tsnamespace_reader _Nullable", "Ptr">;
def ABI_tsresume : RuntimeType<"tsresume", "Ptr">;
def ABI_tsresume_frame_Ptr : RuntimeType<"tsresume_frame *", "Ptr">;
def ABI_tsstack_frame_Nonnull_Ptr : RuntimeType<"struct tsstack_frame * _Nonnull", "Ptr">;
def ABI_tsstr_Ptr : RuntimeType<"tsstr *", "Ptr">;
def ABI_tsv : RuntimeType<"tsv", "Word">;
def ABI_tsv_Ptr : RuntimeType<"tsv *", "Ptr">;
def ABI_uint64_t : RuntimeType<"uint64_t", "Word">;
def ABI_uint64_t_Ptr : RuntimeType<"uint64_t *", "Ptr">;
def ABI_uint8_t_Ptr : RuntimeType<"uint8_t *", "Ptr">;
def ABI_void : RuntimeType<"void", "Void">;
def ABI_void_Nonnull_Ptr : RuntimeType<"void * _Nonnull", "Ptr">;
def ABI_void_Ptr : RuntimeType<"void *", "Ptr">;

def tsllvm_rt_arg :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t, ABI_uint64_t], ["pure"]>;
def tsllvm_rt_arguments_map : RuntimeEntry<ABI_void, [ABI_tsv, ABI_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_arguments_new :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_const_tsv_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_array_append : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_array_constructor : RuntimeEntry<ABI_tsv, []>;
def tsllvm_rt_array_direct :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_const_tsv_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_array_elide : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_array_invoke :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_const_tsv_Ptr, ABI_uint64_t, ABI_const_uint8_t_Ptr,
        ABI_int64_t, ABI_uint64_t]>;
def tsllvm_rt_array_method :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_uint64_t, ABI_uint64_t_Ptr]>;
def tsllvm_rt_array_new : RuntimeEntry<ABI_tsv, []>;
def tsllvm_rt_array_spread :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_const_char_Ptr, ABI_int64_t]>;
def tsllvm_rt_async_delegate :
    RuntimeEntry<ABI_tsv, [ABI_tsasync_iterator_Ptr, ABI_uint64_t, ABI_tsv]>;
def tsllvm_rt_async_delegate_action : RuntimeEntry<ABI_uint64_t, [ABI_tsasync_iterator_Ptr]>;
def tsllvm_rt_async_drain : RuntimeEntry<ABI_void, [ABI_uint64_t]>;
def tsllvm_rt_async_frame :
    RuntimeEntry<ABI_tsresume_frame_Ptr, [ABI_tsresume, ABI_uint64_t, ABI_const_uint8_t_Ptr]>;
def tsllvm_rt_async_function : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_async_generator_create :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsresume, ABI_uint64_t, ABI_const_uint8_t_Ptr]>;
def tsllvm_rt_async_generator_frame_ref : RuntimeEntry<ABI_tsresume_frame_Ptr, [ABI_tsv]>;
def tsllvm_rt_async_generator_function : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_async_generator_park :
    RuntimeEntry<ABI_tsv, [ABI_tsresume_frame_Ptr, ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_async_install : RuntimeEntry<ABI_void, []>;
def tsllvm_rt_async_iterator_close : RuntimeEntry<ABI_tsv, [ABI_tsasync_iterator_Ptr]>;
def tsllvm_rt_async_iterator_close_needed : RuntimeEntry<ABI_tsv, [ABI_tsasync_iterator_Ptr]>;
def tsllvm_rt_async_iterator_next : RuntimeEntry<ABI_tsv, [ABI_tsasync_iterator_Ptr]>;
def tsllvm_rt_async_iterator_open :
    RuntimeEntry<ABI_tsasync_iterator_Ptr, [ABI_tsv, ABI_const_char_Ptr, ABI_uint64_t]>;
def tsllvm_rt_async_iterator_result : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_async_park : RuntimeEntry<ABI_tsv, [ABI_tsresume_frame_Ptr, ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_async_park_at :
    RuntimeEntry<ABI_tsv, [ABI_tsresume_frame_Ptr, ABI_tsv, ABI_uint64_t,
                           ABI_const_uint8_t_Ptr]>;
def tsllvm_rt_async_rejected : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_async_run : RuntimeEntry<ABI_tsv, [ABI_tsresume_frame_Ptr]>;
def tsllvm_rt_await_prepare : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_await_pristine : RuntimeEntry<ABI_tsv, []>;
def tsllvm_rt_bigint_lit : RuntimeEntry<ABI_tsv, [ABI_tsv_Ptr, ABI_const_char_Ptr, ABI_uint64_t]>;
def tsllvm_rt_binary_add : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_add_string : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_bitand : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_bitand_wide : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_bitor : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_bitor_wide : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_bitxor : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_bitxor_wide : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_div : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_eq : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_exp : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_ge : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_ge_string : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_gt : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_gt_string : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_le : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_le_string : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_lt : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_lt_string : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_mod : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_mul : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_ne : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_sar : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_sar_wide : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_seq : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_shl : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_shl_wide : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_shr : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_shr_wide : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_sne : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_binary_sub : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_builtin_ArrayBuffer : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Atomics_add : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Atomics_and : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Atomics_compareExchange :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Atomics_exchange : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Atomics_isLockFree : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Atomics_load : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Atomics_notify : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Atomics_or : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Atomics_pause : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Atomics_store : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Atomics_sub : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Atomics_wait : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Atomics_waitAsync : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Atomics_xor : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_BigInt : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_BigInt64Array : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_BigUint64Array : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Boolean : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_DataView : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Date : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Date_UTC : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Date_now : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Date_parse : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_DisposableStack : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_FinalizationRegistry :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Float16Array : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Float32Array : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Float64Array : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Function : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Int16Array : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Int32Array : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Int8Array : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_JSON_isRawJSON : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_JSON_parse : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_JSON_rawJSON : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_JSON_stringify : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Map : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Number : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Object : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Proxy : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Proxy_revocable : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Reflect_apply : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Reflect_construct : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Reflect_defineProperty :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Reflect_deleteProperty :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Reflect_get : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Reflect_getOwnPropertyDescriptor :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Reflect_getPrototypeOf :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Reflect_has : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Reflect_isExtensible :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Reflect_ownKeys : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Reflect_preventExtensions :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Reflect_set : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Reflect_setPrototypeOf :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_RegExp : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Set : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_SharedArrayBuffer : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_String : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_String_fromCharCode :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_String_fromCodePoint :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_String_raw : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Symbol : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Uint16Array : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Uint32Array : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Uint8Array : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_Uint8ClampedArray : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_WeakMap : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_WeakRef : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_WeakSet : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_assert : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_buffer : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_console : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_count : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_countReset : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_debug : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_dir : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_dns_promises : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_error : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_eval_assign_global : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_eval_check_global : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_eval_define_global : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_eval_original : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_eval_resolve_global :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_events : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_ffi : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_fs : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_fs_promises : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_group : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_groupCollapsed : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_groupEnd : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_info : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_is_async_function_constructor :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_is_async_generator_function_constructor :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_is_generator_function_constructor :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_json_stringify_record :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_log : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_matches_dynamic_arguments :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_matches_dynamic_forwarder :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_module : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_os : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_path : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_path_posix : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_path_win32 : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_perf_hooks : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_process : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_script_declare_lexical :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_script_delete_global :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_script_write_lexical :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_snapshot_apply_arguments :
    RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_template_object : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_builtin_timers : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_tty : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_url : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_util : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_builtin_warn : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_call : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_capture_ref : RuntimeEntry<ABI_tscell_Nullable_Ptr, [ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_capture_set_ref :
    RuntimeEntry<ABI_void, [ABI_tsv, ABI_uint64_t, ABI_tscell_Nonnull_Ptr], ["nonnull(3)"]>;
def tsllvm_rt_capture_set_value : RuntimeEntry<ABI_void, [ABI_tsv, ABI_uint64_t, ABI_tsv]>;
def tsllvm_rt_capture_value : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_cell : RuntimeEntry<ABI_tscell_Nonnull_Ptr, [ABI_tsv], ["returns_nonnull"]>;
def tsllvm_rt_cell_alloc : RuntimeEntry<ABI_void_Nonnull_Ptr, [], ["returns_nonnull"]>;
def tsllvm_rt_check_init : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_const_char_Ptr, ABI_int64_t]>;
def tsllvm_rt_cjs_async_module : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_cjs_child : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_cjs_cycle : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_cjs_executing : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_cjs_install_parent : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_cjs_missing : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_cjs_package_error : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_cjs_partial_exports : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_cjs_restore_exports : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_cjs_save_exports : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_cjs_set_executing : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_cjs_stage_wrapper : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_cjs_take_exports : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_cjs_take_wrapper : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_cjs_validate : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_cjs_validate_resolve : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_class_create : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_class_field : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_class_method :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_class_parent : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_class_prototype : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_class_static : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_class_static_key : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_closure :
    RuntimeEntry<ABI_tsv, [ABI_tscode_Nonnull, ABI_tsv, ABI_tsv, ABI_uint64_t, ABI_int32_t,
        ABI_uint64_t], ["nonnull(1)"]>;
def tsllvm_rt_console :
    RuntimeEntry<ABI_void, [ABI_int32_t, ABI_const_tsv_Ptr, ABI_uint64_t, ABI_int32_t]>;
def tsllvm_rt_console_count : RuntimeEntry<ABI_void, [ABI_int32_t, ABI_tsv, ABI_int32_t]>;
def tsllvm_rt_console_group : RuntimeEntry<ABI_void, []>;
def tsllvm_rt_console_group_end : RuntimeEntry<ABI_void, []>;
def tsllvm_rt_console_one : RuntimeEntry<ABI_void, [ABI_int32_t, ABI_tsv, ABI_int32_t]>;
def tsllvm_rt_console_status : RuntimeEntry<ABI_tsv, []>;
def tsllvm_rt_console_write :
    RuntimeEntry<ABI_void, [ABI_int32_t, ABI_const_char_Ptr, ABI_uint64_t], ["always_inline"]>;
def tsllvm_rt_console_write_grouped :
    RuntimeEntry<ABI_void, [ABI_int32_t, ABI_const_char_Ptr, ABI_uint64_t]>;
def tsllvm_rt_construct :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_const_tsv_Ptr, ABI_uint64_t, ABI_const_uint8_t_Ptr,
        ABI_int64_t]>;
def tsllvm_rt_construct_spread :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_const_uint8_t_Ptr, ABI_int64_t]>;
def tsllvm_rt_constructor_return : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_constructor_this : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_copy_data_properties :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_delegate_step :
    RuntimeEntry<ABI_tsv, [ABI_tsiterator_record_Ptr, ABI_uint64_t, ABI_tsv]>;
def tsllvm_rt_disposal_scope_add :
    RuntimeEntry<ABI_tsv, [ABI_tsdisposable_resource_Ptr_Ptr, ABI_tsv]>;
def tsllvm_rt_disposal_scope_add_async :
    RuntimeEntry<ABI_tsv, [ABI_tsdisposable_resource_Ptr_Ptr, ABI_tsv]>;
def tsllvm_rt_disposal_scope_advance :
    RuntimeEntry<ABI_tsv, [ABI_tsasync_disposal_Ptr, ABI_uint64_t, ABI_tsv]>;
def tsllvm_rt_disposal_scope_begin_async :
    RuntimeEntry<ABI_tsasync_disposal_Ptr, [ABI_tsdisposable_resource_Ptr_Ptr, ABI_tsv,
        ABI_uint64_t]>;
def tsllvm_rt_disposal_scope_close :
    RuntimeEntry<ABI_tsv, [ABI_tsdisposable_resource_Ptr_Ptr, ABI_tsv, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_disposal_scope_done : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_disposal_scope_open :
    RuntimeEntry<ABI_tsdisposable_resource_Ptr_Ptr, [ABI_tsdisposable_resource_Ptr_Ptr]>;
def tsllvm_rt_exception_site : RuntimeEntry<ABI_uint64_t, []>;
def tsllvm_rt_f64_span : RuntimeEntry<ABI_uint8_t_Ptr, [ABI_tsv, ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_ffi_box : RuntimeEntry<ABI_tsv, [ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_ffi_convert :
    RuntimeEntry<ABI_int32_t, [ABI_tsv, ABI_uint64_t, ABI_uint64_t, ABI_uint64_t_Ptr,
        ABI_char_Ptr_Ptr]>;
def tsllvm_rt_ffi_free_strings : RuntimeEntry<ABI_void, [ABI_char_Ptr_Ptr, ABI_uint64_t]>;
def tsllvm_rt_ffi_open_begin :
    RuntimeEntry<ABI_void_Ptr, [ABI_tsv, ABI_const_tsv_Ptr, ABI_uint64_t, ABI_int32_t]>;
def tsllvm_rt_ffi_open_bind :
    RuntimeEntry<ABI_void, [ABI_void_Ptr, ABI_const_char_Ptr, ABI_tscode, ABI_void_Ptr,
        ABI_uint64_t]>;
def tsllvm_rt_ffi_open_error :
    RuntimeEntry<ABI_void, [ABI_void_Ptr, ABI_int32_t, ABI_const_char_Ptr]>;
def tsllvm_rt_ffi_open_finish : RuntimeEntry<ABI_tsv, [ABI_void_Ptr]>;
def tsllvm_rt_ffi_prepare : RuntimeEntry<ABI_void_Ptr, [ABI_tsv, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_for_in : RuntimeEntry<ABI_tsforin_Ptr, [ABI_tsv]>;
def tsllvm_rt_for_in_next : RuntimeEntry<ABI_tsv, [ABI_tsforin_Ptr]>;
def tsllvm_rt_frame_create :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsresume, ABI_uint64_t, ABI_const_uint8_t_Ptr]>;
def tsllvm_rt_frame_load : RuntimeEntry<ABI_uint64_t, [ABI_tsresume_frame_Ptr, ABI_uint64_t]>;
def tsllvm_rt_frame_ref : RuntimeEntry<ABI_tsresume_frame_Ptr, [ABI_tsv]>;
def tsllvm_rt_frame_store :
    RuntimeEntry<ABI_void, [ABI_tsresume_frame_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_frame_suspend :
    RuntimeEntry<ABI_tsv, [ABI_tsresume_frame_Ptr, ABI_uint64_t, ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_function_set_name : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_generator_fold_guard : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_generator_function : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_heap_poll :
    RuntimeEntry<ABI_void, [ABI_const_uint64_t_Ptr, ABI_uint64_t, ABI_uint64_t], ["RT_COLD_PATH"],
        ["cold"]>;
def tsllvm_rt_heap_poll_due : RuntimeEntry<ABI_int32_t, []>;
def tsllvm_rt_heap_pop_frame : RuntimeEntry<ABI_void, [ABI_tsheap_frame_roots_Ptr]>;
def tsllvm_rt_heap_push_frame :
    RuntimeEntry<ABI_void, [ABI_tsheap_frame_roots_Ptr, ABI_const_uint64_t_Ptr,
        ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_heap_resume_poll_due :
    RuntimeEntry<ABI_int32_t, [ABI_const_tsresume_frame_Ptr]>;
def tsllvm_rt_home_base : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_home_get : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_home_set : RuntimeEntry<ABI_void, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_import_builtin : RuntimeEntry<ABI_tsv, [ABI_tsmodule_entry, ABI_tsv]>;
def tsllvm_rt_import_missing : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_import_module :
    RuntimeEntry<ABI_tsv, [ABI_tsmodule_entry, ABI_tsmodule_entry, ABI_const_tsv_Ptr,
        ABI_uint64_t]>;
def tsllvm_rt_import_string : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_instanceof : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_canonicalize_locales : RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_tsv]>;
def tsllvm_rt_intl_canonicalizer_value : RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer]>;
def tsllvm_rt_intl_collator_at_locale :
    RuntimeEntry<ABI_tsv, [ABI_intl_compare_at_locale_fn, ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_collator_en_us :
    RuntimeEntry<ABI_tsv, [ABI_intl_compare_fn, ABI_int32_t, ABI_const_char_Ptr, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_collator_options :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_collator_resolver, ABI_const_char_Ptr,
        ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_collator_value :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_collator_resolver,
        ABI_intl_compare_at_locale_fn, ABI_intl_collator_describer, ABI_intl_locale_support]>;
def tsllvm_rt_intl_date_at_locale :
    RuntimeEntry<ABI_tsv, [ABI_intl_date_locale_format_fn, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_date_configure :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_date_locale_config,
        ABI_intl_date_zone_fn, ABI_intl_date_prepare_fn, ABI_tsv, ABI_tsv, ABI_tsv_Ptr, ABI_tsv_Ptr,
        ABI_tsv_Ptr]>;
def tsllvm_rt_intl_date_configured :
    RuntimeEntry<ABI_tsv, [ABI_intl_date_configured_format, ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv,
        ABI_tsv]>;
def tsllvm_rt_intl_date_en_us : RuntimeEntry<ABI_tsv, [ABI_intl_date_format_fn, ABI_tsv]>;
def tsllvm_rt_intl_date_method_at_locale :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_locale_resolver,
        ABI_intl_date_locale_method_fn, ABI_tsv, ABI_tsv, ABI_int32_t]>;
def tsllvm_rt_intl_date_method_en_us :
    RuntimeEntry<ABI_tsv, [ABI_intl_date_method_fn, ABI_tsv, ABI_int32_t]>;
def tsllvm_rt_intl_date_method_options :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_date_locale_config,
        ABI_intl_date_zone_fn, ABI_intl_date_prepare_fn, ABI_intl_date_configured_format, ABI_tsv,
        ABI_tsv, ABI_tsv, ABI_int32_t]>;
def tsllvm_rt_intl_date_method_with_skeleton_en_us :
    RuntimeEntry<ABI_tsv, [ABI_intl_date_skeleton_fn, ABI_const_char_Ptr, ABI_int32_t, ABI_tsv,
        ABI_tsv, ABI_intl_date_zone_fn]>;
def tsllvm_rt_intl_date_method_with_styles_en_us :
    RuntimeEntry<ABI_tsv, [ABI_intl_date_styles_fn, ABI_int32_t, ABI_int32_t, ABI_tsv, ABI_tsv,
        ABI_intl_date_zone_fn]>;
def tsllvm_rt_intl_date_parts_configured :
    RuntimeEntry<ABI_tsv, [ABI_tsllvm_icu_date_parts_fn, ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv,
        ABI_tsv]>;
def tsllvm_rt_intl_date_prepare : RuntimeEntry<ABI_tsv, [ABI_intl_date_prepare_fn]>;
def tsllvm_rt_intl_date_range :
    RuntimeEntry<ABI_tsv, [ABI_tsllvm_icu_date_range_fn, ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv,
        ABI_tsv, ABI_tsv, ABI_int32_t]>;
def tsllvm_rt_intl_date_value :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_date_locale_config,
        ABI_intl_date_zone_fn, ABI_intl_date_prepare_fn, ABI_intl_date_configured_format,
        ABI_tsllvm_icu_date_parts_fn, ABI_tsllvm_icu_date_range_fn, ABI_tsllvm_icu_date_describe_fn,
        ABI_intl_locale_support]>;
def tsllvm_rt_intl_date_with_skeleton_en_us :
    RuntimeEntry<ABI_tsv, [ABI_intl_date_skeleton_fn, ABI_const_char_Ptr, ABI_int32_t, ABI_tsv,
        ABI_tsv]>;
def tsllvm_rt_intl_date_with_styles_en_us :
    RuntimeEntry<ABI_tsv, [ABI_intl_date_styles_fn, ABI_int32_t, ABI_int32_t, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_date_zone : RuntimeEntry<ABI_tsv, [ABI_intl_date_zone_fn, ABI_tsv]>;
def tsllvm_rt_intl_display_configure :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_locale_resolver, ABI_tsv, ABI_tsv,
        ABI_tsv_Ptr]>;
def tsllvm_rt_intl_display_name :
    RuntimeEntry<ABI_tsv, [ABI_intl_display_lookup_locale_fn, ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_display_name_en_us :
    RuntimeEntry<ABI_tsv, [ABI_intl_display_lookup_fn, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_display_options : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_intl_display_value :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_locale_resolver,
        ABI_intl_display_lookup_locale_fn, ABI_intl_locale_support, ABI_intl_display_describe_fn]>;
def tsllvm_rt_intl_list_at_locale :
    RuntimeEntry<ABI_tsv, [ABI_intl_list_format_at_locale_fn, ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_list_en_us : RuntimeEntry<ABI_tsv, [ABI_intl_list_format_fn, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_list_options : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_intl_list_parts_at_locale :
    RuntimeEntry<ABI_tsv, [ABI_intl_list_parts_at_locale_fn, ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_list_parts_en_us :
    RuntimeEntry<ABI_tsv, [ABI_intl_list_parts_fn, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_list_resolve_locale :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_locale_resolver, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_list_style : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_intl_list_value :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_locale_resolver,
        ABI_intl_list_format_at_locale_fn, ABI_intl_list_parts_at_locale_fn,
        ABI_intl_locale_support]>;
def tsllvm_rt_intl_locale_compare_invoke :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_collator_resolver,
        ABI_intl_compare_at_locale_fn, ABI_tsv, ABI_tsv, ABI_const_tsv_Ptr, ABI_uint64_t,
        ABI_const_uint8_t_Ptr, ABI_int64_t]>;
def tsllvm_rt_intl_locale_compare_lookup : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_intl_locale_configure :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_locale_builder_open,
        ABI_intl_locale_builder_set, ABI_intl_locale_builder_finish, ABI_intl_locale_builder_close,
        ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_locale_property :
    RuntimeEntry<ABI_tsv, [ABI_intl_locale_getter, ABI_tsv, ABI_int32_t]>;
def tsllvm_rt_intl_locale_text_info :
    RuntimeEntry<ABI_tsv, [ABI_intl_locale_text_direction, ABI_tsv]>;
def tsllvm_rt_intl_locale_to_string : RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_tsv]>;
def tsllvm_rt_intl_locale_transform :
    RuntimeEntry<ABI_tsv, [ABI_intl_locale_transform, ABI_tsv, ABI_int32_t]>;
def tsllvm_rt_intl_locale_value :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_locale_builder_open,
        ABI_intl_locale_builder_set, ABI_intl_locale_builder_finish, ABI_intl_locale_builder_close,
        ABI_intl_locale_getter, ABI_intl_locale_transform, ABI_intl_locale_text_direction,
        ABI_intl_locale_week, ABI_intl_locale_values_fn]>;
def tsllvm_rt_intl_locale_values :
    RuntimeEntry<ABI_tsv, [ABI_intl_locale_values_fn, ABI_tsv, ABI_int32_t]>;
def tsllvm_rt_intl_locale_week_info : RuntimeEntry<ABI_tsv, [ABI_intl_locale_week, ABI_tsv]>;
def tsllvm_rt_intl_number_at_locale :
    RuntimeEntry<ABI_tsv, [ABI_intl_localized_number_format, ABI_tsv, ABI_const_char_Ptr, ABI_tsv]>;
def tsllvm_rt_intl_number_configure :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_number_locale_config,
        ABI_intl_currency_digits, ABI_const_char_Ptr, ABI_tsv, ABI_tsv, ABI_tsv_Ptr, ABI_tsv_Ptr]>;
def tsllvm_rt_intl_number_configured :
    RuntimeEntry<ABI_tsv, [ABI_intl_localized_number_format, ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_number_en_us : RuntimeEntry<ABI_tsv, [ABI_intl_default_number_format, ABI_tsv]>;
def tsllvm_rt_intl_number_parts_at_locale :
    RuntimeEntry<ABI_tsv, [ABI_intl_number_locale_parts_fn, ABI_tsv, ABI_const_char_Ptr, ABI_tsv]>;
def tsllvm_rt_intl_number_parts_configured :
    RuntimeEntry<ABI_tsv, [ABI_intl_number_locale_parts_fn, ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_number_parts_en_us :
    RuntimeEntry<ABI_tsv, [ABI_intl_number_parts_fn, ABI_const_char_Ptr, ABI_tsv]>;
def tsllvm_rt_intl_number_range :
    RuntimeEntry<ABI_tsv, [ABI_tsllvm_icu_number_range_fn, ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv,
        ABI_tsv, ABI_int32_t]>;
def tsllvm_rt_intl_number_value :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_number_locale_config,
        ABI_intl_currency_digits, ABI_intl_localized_number_format, ABI_intl_number_locale_parts_fn,
        ABI_tsllvm_icu_number_range_fn, ABI_intl_numbering_system, ABI_intl_locale_support]>;
def tsllvm_rt_intl_number_with_skeleton_en_us :
    RuntimeEntry<ABI_tsv, [ABI_intl_number_skeleton_format, ABI_const_char_Ptr, ABI_tsv]>;
def tsllvm_rt_intl_plural_at_locale :
    RuntimeEntry<ABI_tsv, [ABI_intl_plural_select_at_locale_fn, ABI_tsv, ABI_tsv, ABI_tsv,
        ABI_tsv]>;
def tsllvm_rt_intl_plural_configure :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_locale_resolver, ABI_tsv, ABI_tsv,
        ABI_tsv_Ptr, ABI_tsv_Ptr]>;
def tsllvm_rt_intl_plural_en_us :
    RuntimeEntry<ABI_tsv, [ABI_intl_plural_select_fn, ABI_const_char_Ptr, ABI_int32_t, ABI_tsv]>;
def tsllvm_rt_intl_plural_range :
    RuntimeEntry<ABI_tsv, [ABI_intl_plural_range_fn, ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_plural_value :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_locale_resolver,
        ABI_intl_plural_select_at_locale_fn, ABI_intl_plural_range_fn,
        ABI_intl_plural_categories_fn, ABI_intl_locale_support]>;
def tsllvm_rt_intl_relative_at_locale :
    RuntimeEntry<ABI_tsv, [ABI_intl_relative_locale_format_fn, ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_relative_configure :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_relative_locale_resolver, ABI_tsv,
        ABI_tsv, ABI_tsv_Ptr]>;
def tsllvm_rt_intl_relative_en_us :
    RuntimeEntry<ABI_tsv, [ABI_intl_relative_format_fn, ABI_int32_t, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_relative_parts_at_locale :
    RuntimeEntry<ABI_tsv, [ABI_intl_relative_locale_parts_fn, ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_relative_parts_en_us :
    RuntimeEntry<ABI_tsv, [ABI_intl_relative_parts_fn, ABI_int32_t, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_relative_value :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_relative_locale_resolver,
        ABI_intl_relative_locale_format_fn, ABI_intl_relative_locale_parts_fn,
        ABI_intl_relative_numbering, ABI_intl_locale_support]>;
def tsllvm_rt_intl_resolve_locale :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_locale_resolver, ABI_tsv]>;
def tsllvm_rt_intl_segment_configure :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_locale_resolver, ABI_tsv, ABI_tsv,
        ABI_tsv_Ptr]>;
def tsllvm_rt_intl_segment_containing :
    RuntimeEntry<ABI_tsv, [ABI_intl_segment_find_locale_fn, ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_segment_containing_en_us :
    RuntimeEntry<ABI_tsv, [ABI_intl_segment_find_fn, ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_intl_segment_options : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_intl_segmenter_value :
    RuntimeEntry<ABI_tsv, [ABI_intl_canonicalizer, ABI_intl_locale_resolver,
        ABI_intl_segment_find_locale_fn, ABI_intl_locale_support, ABI_intl_segment_open_fn,
        ABI_intl_segment_next_fn, ABI_intl_segment_close_fn]>;
def tsllvm_rt_intl_supported_values : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_intl_supported_values_value : RuntimeEntry<ABI_tsv, []>;
def tsllvm_rt_intrinsic_pristine : RuntimeEntry<ABI_int32_t, [ABI_uint64_t]>;
def tsllvm_rt_intrinsic_value : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_invoke :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_const_tsv_Ptr, ABI_uint64_t, ABI_const_uint8_t_Ptr,
        ABI_int64_t], ["noinline"]>;
def tsllvm_rt_invoke_generator_resume :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_const_tsv_Ptr, ABI_uint64_t, ABI_const_uint8_t_Ptr,
        ABI_int64_t]>;
def tsllvm_rt_invoke_inline :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_const_tsv_Ptr, ABI_uint64_t, ABI_const_uint8_t_Ptr,
        ABI_int64_t], ["always_inline"]>;
def tsllvm_rt_invoke_known :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_const_tsv_Nullable_Ptr, ABI_uint64_t,
        ABI_tscode_Nonnull], ["always_inline", "nonnull(5)"]>;
def tsllvm_rt_invoke_spread :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv, ABI_const_uint8_t_Ptr, ABI_int64_t]>;
def tsllvm_rt_iterator_close : RuntimeEntry<ABI_tsv, [ABI_tsiterator_record_Ptr]>;
def tsllvm_rt_iterator_close_abrupt : RuntimeEntry<ABI_tsv, [ABI_tsiterator_record_Ptr]>;
def tsllvm_rt_iterator_collect : RuntimeEntry<ABI_tsv, [ABI_tsiterator_record_Ptr]>;
def tsllvm_rt_iterator_done : RuntimeEntry<ABI_tsv, [ABI_tsiterator_record_Ptr]>;
def tsllvm_rt_iterator_open :
    RuntimeEntry<ABI_tsiterator_record_Ptr, [ABI_tsv, ABI_const_char_Ptr, ABI_int64_t,
        ABI_tsiterator_record_Ptr]>;
def tsllvm_rt_iterator_step : RuntimeEntry<ABI_tsv, [ABI_tsiterator_record_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_abs : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_acos : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_acosh : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_asin : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_asinh : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_atan : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_atan2 : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_atanh : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_cbrt : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_ceil : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_clz32 : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_cos : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_cosh : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_exp : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_expm1 : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_f16round : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_floor : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_fround : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_hypot : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_imul : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_log : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_log10 : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_log1p : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_log2 : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_max : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_min : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_pow : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_random : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_round : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_sign : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_sin : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_sinh : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_sqrt : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_tan : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_tanh : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_math_trunc : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t]>;
def tsllvm_rt_module_allocate : RuntimeEntry<ABI_void, [ABI_uint64_t]>;
def tsllvm_rt_module_await_location :
    RuntimeEntry<ABI_void, [ABI_uint64_t, ABI_const_char_Ptr, ABI_uint64_t]>;
def tsllvm_rt_module_define :
    RuntimeEntry<ABI_void, [ABI_uint64_t, ABI_tsmodule_entry, ABI_tsmodule_entry, ABI_uint64_t,
        ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_module_edge : RuntimeEntry<ABI_void, [ABI_uint64_t, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_module_entry : RuntimeEntry<ABI_void, [ABI_uint64_t]>;
def tsllvm_rt_module_evaluate : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_module_evaluating : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_module_import :
    RuntimeEntry<ABI_tsv, [ABI_uint64_t, ABI_tsmodule_entry, ABI_tsmodule_entry, ABI_uint64_t]>;
def tsllvm_rt_module_require : RuntimeEntry<ABI_tsv, [ABI_uint64_t, ABI_uint64_t, ABI_tsv]>;
def tsllvm_rt_module_require_origin : RuntimeEntry<ABI_tsv, [ABI_uint64_t]>;
def tsllvm_rt_namespace_export :
    RuntimeEntry<ABI_void, [ABI_tsv, ABI_tsv, ABI_tsnamespace_reader_Nullable, ABI_tsv]>;
def tsllvm_rt_namespace_new : RuntimeEntry<ABI_tsv, []>;
def tsllvm_rt_number_box : RuntimeEntry<ABI_tsv, [ABI_double]>;
def tsllvm_rt_number_to_int32 : RuntimeEntry<ABI_int32_t, [ABI_double], ["const"]>;
def tsllvm_rt_number_unbox : RuntimeEntry<ABI_double, [ABI_tsv], ["const"]>;
def tsllvm_rt_object_define : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_object_delete : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_object_get : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_uint64_t_Ptr]>;
def tsllvm_rt_object_get_elements_hinted :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_uint64_t_Ptr, ABI_uint64_t]>;
def tsllvm_rt_object_get_hinted :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsliteral_read_cache_Ptr, ABI_const_uint64_t_Ptr, ABI_uint64_t]>;
def tsllvm_rt_object_get_i32_key : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_int32_t, ABI_uint64_t_Ptr]>;
def tsllvm_rt_object_get_literal : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsliteral_read_cache_Ptr, ABI_const_uint64_t_Ptr]>;
def tsllvm_rt_object_get_number_key : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_uint64_t_Ptr]>;
def tsllvm_rt_object_has : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_object_new : RuntimeEntry<ABI_tsv, []>;
def tsllvm_rt_object_own_export : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_object_set : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_object_set_i32_key :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_int32_t, ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_object_set_literal :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv, ABI_uint64_t, ABI_uint64_t_Ptr]>;
def tsllvm_rt_object_set_number_key :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_private_get : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_private_has : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_private_set : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_process_entry : RuntimeEntry<ABI_void, [ABI_tsv]>;
def tsllvm_rt_property_key : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_raise : RuntimeEntry<ABI_void, [ABI_tsv], ["cold", "noinline"]>;
def tsllvm_rt_raise_at : RuntimeEntry<ABI_void, [ABI_tsv, ABI_const_uint8_t_Ptr]>;
def tsllvm_rt_realm_get :
    RuntimeEntry<ABI_tsv, [ABI_const_uint8_t_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_realm_global : RuntimeEntry<ABI_tsv, []>;
def tsllvm_rt_regexp_assert :
    RuntimeEntry<ABI_uint64_t, [ABI_rx_state_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_regexp_character :
    RuntimeEntry<ABI_uint64_t, [ABI_rx_state_Ptr, ABI_const_uint8_t_Ptr, ABI_uint64_t,
        ABI_uint64_t]>;
def tsllvm_rt_regexp_clear :
    RuntimeEntry<ABI_uint64_t, [ABI_rx_state_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_regexp_depth :
    RuntimeEntry<ABI_uint64_t, [ABI_rx_state_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_regexp_get :
    RuntimeEntry<ABI_uint64_t, [ABI_rx_state_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_regexp_new :
    RuntimeEntry<ABI_tsv, [ABI_rx_matcher, ABI_const_uint8_t_Ptr, ABI_uint64_t, ABI_uint64_t,
        ABI_uint64_t, ABI_uint64_t, ABI_uint64_t, ABI_const_char_Ptr,
        ABI_const_uint8_t_Ptr]>;
def tsllvm_rt_regexp_pop :
    RuntimeEntry<ABI_uint64_t, [ABI_rx_state_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_regexp_push :
    RuntimeEntry<ABI_uint64_t, [ABI_rx_state_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_regexp_read :
    RuntimeEntry<ABI_uint64_t, [ABI_rx_state_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_regexp_reference :
    RuntimeEntry<ABI_uint64_t, [ABI_rx_state_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_regexp_set :
    RuntimeEntry<ABI_uint64_t, [ABI_rx_state_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_regexp_truncate :
    RuntimeEntry<ABI_uint64_t, [ABI_rx_state_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_regexp_visit :
    RuntimeEntry<ABI_uint64_t, [ABI_rx_state_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_report_esm_exception :
    RuntimeEntry<ABI_void, [], ["cold", "noinline", "noreturn"], ["cold", "noreturn"]>;
def tsllvm_rt_report_exception :
    RuntimeEntry<ABI_void, [], ["cold", "noinline", "noreturn"], ["cold", "noreturn"]>;
def tsllvm_rt_rest : RuntimeEntry<ABI_tsv, [ABI_const_tsv_Ptr, ABI_uint64_t, ABI_uint64_t]>;
def tsllvm_rt_resume_raise : RuntimeEntry<ABI_void, [ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_sloppy_receiver : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_stable_own_data : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_stable_own_data_hinted : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_stack_capture : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv]>;
def tsllvm_rt_stack_enter :
    RuntimeEntry<ABI_void,
        [ABI_tsstack_frame_Nonnull_Ptr, ABI_const_uint8_t_Nullable_Ptr, ABI_tsv]>;
def tsllvm_rt_stack_enter_with_receiver :
    RuntimeEntry<ABI_void,
        [ABI_tsstack_frame_Nonnull_Ptr, ABI_const_uint8_t_Nullable_Ptr, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_stack_format_frame :
    RuntimeEntry<ABI_tsv, [ABI_const_uint8_t_Nullable_Ptr, ABI_uint64_t]>;
def tsllvm_rt_stack_guard : RuntimeEntry<ABI_tsv, []>;
def tsllvm_rt_stack_leave : RuntimeEntry<ABI_void, [ABI_tsstack_frame_Nonnull_Ptr]>;
def tsllvm_rt_stack_site_at :
    RuntimeEntry<ABI_const_uint8_t_Nullable_Ptr, [ABI_uint64_t]>;
def tsllvm_rt_string_lit :
    RuntimeEntry<ABI_tsv, [ABI_uint64_t_Ptr, ABI_const_char_Ptr, ABI_int64_t]>;
def tsllvm_rt_string_ref_equal :
    RuntimeEntry<ABI_int32_t, [ABI_const_tsstr_Ptr, ABI_const_tsstr_Ptr], ["pure"]>;
def tsllvm_rt_string_ref_lit :
    RuntimeEntry<ABI_tsstr_Ptr, [ABI_uint64_t_Ptr, ABI_const_char_Ptr, ABI_int64_t]>;
def tsllvm_rt_string_ref_truthy : RuntimeEntry<ABI_int32_t, [ABI_const_tsstr_Ptr], ["pure"]>;
def tsllvm_rt_super_call :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv_Ptr, ABI_const_tsv_Ptr,
        ABI_uint64_t]>;
def tsllvm_rt_super_delete : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_super_get : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv]>;
def tsllvm_rt_super_set : RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv, ABI_uint64_t]>;
def tsllvm_rt_super_spread :
    RuntimeEntry<ABI_tsv, [ABI_tsv, ABI_tsv, ABI_tsv, ABI_tsv_Ptr, ABI_tsv]>;
def tsllvm_rt_take_exception : RuntimeEntry<ABI_tsv, []>;
def tsllvm_rt_test262_install : RuntimeEntry<ABI_void, []>;
def tsllvm_rt_test262_lexical_ref :
    RuntimeEntry<ABI_tsv_Ptr, [ABI_const_uint8_t_Ptr, ABI_uint64_t]>;
def tsllvm_rt_test262_register :
    RuntimeEntry<ABI_void, [ABI_const_uint8_t_Ptr, ABI_uint64_t, ABI_tsmodule_entry]>;
def tsllvm_rt_throw_error :
    RuntimeEntry<ABI_void, [ABI_const_char_Ptr, ABI_int64_t, ABI_const_char_Ptr, ABI_int64_t],
        ["cold", "noinline"]>;
def tsllvm_rt_truthy : RuntimeEntry<ABI_int32_t, [ABI_tsv]>;
def tsllvm_rt_unary_bitnot : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_unary_dec : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_unary_inc : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_unary_neg : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_unary_not : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_unary_plus : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_unary_tonumeric : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_unary_tostring : RuntimeEntry<ABI_tsv, [ABI_tsv]>;
def tsllvm_rt_unary_typeof : RuntimeEntry<ABI_tsv, [ABI_tsv]>;

def ArrayNewOp : RuntimePattern<tsllvm_rt_array_new>;
def ArrayConstructorOp : RuntimePattern<tsllvm_rt_array_constructor>;
def ArrayAppendOp : RuntimePattern<tsllvm_rt_array_append>;
def ArrayElideOp : RuntimePattern<tsllvm_rt_array_elide>;
def AsyncGeneratorFrameRefOp : RuntimePattern<tsllvm_rt_async_generator_frame_ref>;
def AsyncInstallOp : RuntimePattern<tsllvm_rt_async_install>;
def AsyncDrainOp : RuntimePattern<tsllvm_rt_async_drain, "getModule">;
def AsyncGeneratorFunctionOp : RuntimePattern<tsllvm_rt_async_generator_function>;
def AsyncRunOp : RuntimePattern<tsllvm_rt_async_run>;
def AwaitPrepareOp : RuntimePattern<tsllvm_rt_await_prepare>;
def AsyncFunctionOp : RuntimePattern<tsllvm_rt_async_function>;
def AsyncIteratorNextOp : RuntimePattern<tsllvm_rt_async_iterator_next>;
def AsyncIteratorCloseOp : RuntimePattern<tsllvm_rt_async_iterator_close>;
def AsyncIteratorCloseNeededOp : RuntimePattern<tsllvm_rt_async_iterator_close_needed>;
def AsyncIteratorResultOp : RuntimePattern<tsllvm_rt_async_iterator_result>;
def ImportStringOp : RuntimePattern<tsllvm_rt_import_string>;
def AsyncRejectedOp : RuntimePattern<tsllvm_rt_async_rejected>;
def ImportMissingOp : RuntimePattern<tsllvm_rt_import_missing>;
def AsyncDelegateOp : RuntimePattern<tsllvm_rt_async_delegate>;
def AsyncDelegateActionOp : RuntimePattern<tsllvm_rt_async_delegate_action>;
def ClassParentOp : RuntimePattern<tsllvm_rt_class_parent>;
def ClassCreateOp : RuntimePattern<tsllvm_rt_class_create>;
def ClassPrototypeOp : RuntimePattern<tsllvm_rt_class_prototype>;
def FunctionSetNameOp : RuntimePattern<tsllvm_rt_function_set_name>;
def ClassStaticKeyOp : RuntimePattern<tsllvm_rt_class_static_key>;
def ClassMethodOp : RuntimePattern<tsllvm_rt_class_method, "getMode">;
def ClassFieldOp : RuntimePattern<tsllvm_rt_class_field, "getMode">;
def ClassStaticOp : RuntimePattern<tsllvm_rt_class_static, "getMode">;
def HomeSetOp : RuntimePattern<tsllvm_rt_home_set>;
def HomeGetOp : RuntimePattern<tsllvm_rt_home_get>;
def HomeBaseOp : RuntimePattern<tsllvm_rt_home_base>;
def PrivateHasOp : RuntimePattern<tsllvm_rt_private_has>;
def PrivateGetOp : RuntimePattern<tsllvm_rt_private_get>;
def PrivateSetOp : RuntimePattern<tsllvm_rt_private_set>;
def SuperGetOp : RuntimePattern<tsllvm_rt_super_get>;
def SuperSetOp : RuntimePattern<tsllvm_rt_super_set, "getMode">;
def SuperDeleteOp : RuntimePattern<tsllvm_rt_super_delete>;
def ConstructorThisOp : RuntimePattern<tsllvm_rt_constructor_this>;
def ConstructorReturnOp : RuntimePattern<tsllvm_rt_constructor_return>;
def CommonJSChildOp : RuntimePattern<tsllvm_rt_cjs_child, "getMode">;
def CommonJSInstallParentOp : RuntimePattern<tsllvm_rt_cjs_install_parent>;
def CommonJSValidateOp : RuntimePattern<tsllvm_rt_cjs_validate>;
def CommonJSValidateResolveOp : RuntimePattern<tsllvm_rt_cjs_validate_resolve>;
def CommonJSMissingOp : RuntimePattern<tsllvm_rt_cjs_missing>;
def CommonJSAsyncModuleOp : RuntimePattern<tsllvm_rt_cjs_async_module>;
def CommonJSPackageErrorOp : RuntimePattern<tsllvm_rt_cjs_package_error>;
def CommonJSExecutingOp : RuntimePattern<tsllvm_rt_cjs_executing>;
def CommonJSStageWrapperOp : RuntimePattern<tsllvm_rt_cjs_stage_wrapper>;
def CommonJSTakeWrapperOp : RuntimePattern<tsllvm_rt_cjs_take_wrapper>;
def CommonJSSetExecutingOp : RuntimePattern<tsllvm_rt_cjs_set_executing>;
def CommonJSCycleOp : RuntimePattern<tsllvm_rt_cjs_cycle>;
def CommonJSSaveExportsOp : RuntimePattern<tsllvm_rt_cjs_save_exports>;
def CommonJSTakeExportsOp : RuntimePattern<tsllvm_rt_cjs_take_exports>;
def CommonJSPartialExportsOp : RuntimePattern<tsllvm_rt_cjs_partial_exports>;
def CommonJSRestoreExportsOp : RuntimePattern<tsllvm_rt_cjs_restore_exports>;
def DisposalAddOp : RuntimePattern<tsllvm_rt_disposal_scope_add>;
def DisposalAddAsyncOp : RuntimePattern<tsllvm_rt_disposal_scope_add_async>;
def DisposalAdvanceOp : RuntimePattern<tsllvm_rt_disposal_scope_advance>;
def DisposalDoneOp : RuntimePattern<tsllvm_rt_disposal_scope_done>;
def IntlLocaleCompareLookupOp : RuntimePattern<tsllvm_rt_intl_locale_compare_lookup>;
def IntlSegmentOptionsOp : RuntimePattern<tsllvm_rt_intl_segment_options>;
def IntlListOptionsOp : RuntimePattern<tsllvm_rt_intl_list_options>;
def IntlDisplayOptionsOp : RuntimePattern<tsllvm_rt_intl_display_options>;
def IntlListStyleOp : RuntimePattern<tsllvm_rt_intl_list_style>;
def IntlSupportedValuesOp : RuntimePattern<tsllvm_rt_intl_supported_values>;
def IntlSupportedValuesValueOp : RuntimePattern<tsllvm_rt_intl_supported_values_value>;
def IntlCanonicalizeLocalesOp :
    RuntimePattern<tsllvm_rt_intl_canonicalize_locales, "", ["tsllvm_icu_locale_canonicalize"]>;
def IntlCanonicalizerValueOp :
    RuntimePattern<tsllvm_rt_intl_canonicalizer_value, "", ["tsllvm_icu_locale_canonicalize"]>;
def IntlCollatorAtLocaleOp :
    RuntimePattern<tsllvm_rt_intl_collator_at_locale, "", ["tsllvm_icu_collator_at_locale"]>;
def IntlCollatorValueOp :
    RuntimePattern<tsllvm_rt_intl_collator_value, "", ["tsllvm_icu_locale_canonicalize",
        "tsllvm_icu_resolve_collator_options", "tsllvm_icu_collator_at_locale",
        "tsllvm_icu_collator_describe", "tsllvm_icu_collator_supports_locale"]>;
def IntlDatePrepareOp :
    RuntimePattern<tsllvm_rt_intl_date_prepare, "", ["tsllvm_icu_date_prime_default_zone"]>;
def IntlDateAtLocaleOp :
    RuntimePattern<tsllvm_rt_intl_date_at_locale, "", ["tsllvm_icu_date_at_locale"]>;
def IntlDateZoneOp : RuntimePattern<tsllvm_rt_intl_date_zone, "", ["tsllvm_icu_resolve_date_zone"]>;
def IntlLocaleToStringOp :
    RuntimePattern<tsllvm_rt_intl_locale_to_string, "", ["tsllvm_icu_locale_canonicalize"]>;
def IntlDateValueOp :
    RuntimePattern<tsllvm_rt_intl_date_value, "", ["tsllvm_icu_locale_canonicalize",
        "tsllvm_icu_configure_date_locale", "tsllvm_icu_resolve_date_zone",
        "tsllvm_icu_date_prime_default_zone", "tsllvm_icu_date_with_options",
        "tsllvm_icu_date_parts", "tsllvm_icu_date_range", "tsllvm_icu_date_describe",
        "tsllvm_icu_date_supports_locale"]>;
def IntlDisplayNameOp :
    RuntimePattern<tsllvm_rt_intl_display_name, "", ["tsllvm_icu_display_name"]>;
def IntlDisplayValueOp :
    RuntimePattern<tsllvm_rt_intl_display_value, "", ["tsllvm_icu_locale_canonicalize",
        "tsllvm_icu_resolve_display_locale", "tsllvm_icu_display_name",
        "tsllvm_icu_display_supports_locale", "tsllvm_icu_display_resolved_locale"]>;
def IntlListResolveLocaleOp :
    RuntimePattern<tsllvm_rt_intl_list_resolve_locale, "", ["tsllvm_icu_locale_canonicalize",
        "tsllvm_icu_resolve_list_locale"]>;
def IntlListValueOp :
    RuntimePattern<tsllvm_rt_intl_list_value, "", ["tsllvm_icu_locale_canonicalize",
        "tsllvm_icu_resolve_list_locale", "tsllvm_icu_list_at_locale",
        "tsllvm_icu_list_parts_at_locale", "tsllvm_icu_list_supports_locale"]>;
def IntlLocaleConfigureOp :
    RuntimePattern<tsllvm_rt_intl_locale_configure, "", ["tsllvm_icu_locale_canonicalize",
        "tsllvm_icu_locale_builder_open", "tsllvm_icu_locale_builder_set",
        "tsllvm_icu_locale_builder_finish", "tsllvm_icu_locale_builder_close"]>;
def IntlLocaleValueOp :
    RuntimePattern<tsllvm_rt_intl_locale_value, "", ["tsllvm_icu_locale_canonicalize",
        "tsllvm_icu_locale_builder_open", "tsllvm_icu_locale_builder_set",
        "tsllvm_icu_locale_builder_finish", "tsllvm_icu_locale_builder_close",
        "tsllvm_icu_locale_property", "tsllvm_icu_locale_transform",
        "tsllvm_icu_locale_text_direction", "tsllvm_icu_locale_week", "tsllvm_icu_locale_values"]>;
def IntlNumberValueOp :
    RuntimePattern<tsllvm_rt_intl_number_value, "", ["tsllvm_icu_locale_canonicalize",
        "tsllvm_icu_configure_number_locale", "tsllvm_icu_currency_digits",
        "tsllvm_icu_number_at_locale", "tsllvm_icu_number_parts_at_locale",
        "tsllvm_icu_number_range", "tsllvm_icu_numbering_system",
        "tsllvm_icu_number_supports_locale"]>;
def IntlPluralAtLocaleOp :
    RuntimePattern<tsllvm_rt_intl_plural_at_locale, "", ["tsllvm_icu_plural_at_locale"]>;
def IntlPluralRangeOp :
    RuntimePattern<tsllvm_rt_intl_plural_range, "", ["tsllvm_icu_plural_range"]>;
def IntlPluralValueOp :
    RuntimePattern<tsllvm_rt_intl_plural_value, "", ["tsllvm_icu_locale_canonicalize",
        "tsllvm_icu_resolve_plural_locale", "tsllvm_icu_plural_at_locale",
        "tsllvm_icu_plural_range", "tsllvm_icu_plural_categories",
        "tsllvm_icu_plural_supports_locale"]>;
def IntlRelativeValueOp :
    RuntimePattern<tsllvm_rt_intl_relative_value, "", ["tsllvm_icu_locale_canonicalize",
        "tsllvm_icu_resolve_relative_locale", "tsllvm_icu_relative_at_locale",
        "tsllvm_icu_relative_parts_at_locale", "tsllvm_icu_relative_numbering_system",
        "tsllvm_icu_relative_supports_locale"]>;
def IntlSegmentContainingOp :
    RuntimePattern<tsllvm_rt_intl_segment_containing, "", ["tsllvm_icu_segment_containing"]>;
def IntlSegmenterValueOp :
    RuntimePattern<tsllvm_rt_intl_segmenter_value, "", ["tsllvm_icu_locale_canonicalize",
        "tsllvm_icu_resolve_segmenter_locale", "tsllvm_icu_segment_containing",
        "tsllvm_icu_segmenter_supports_locale", "tsllvm_icu_segment_iterator_open",
        "tsllvm_icu_segment_iterator_next", "tsllvm_icu_segment_iterator_close"]>;
def InvokeSpreadOp : RuntimePattern<tsllvm_rt_invoke_spread, "getLabel">;
def ConstructSpreadOp : RuntimePattern<tsllvm_rt_construct_spread, "getLabel">;
def IteratorStepOp : RuntimePattern<tsllvm_rt_iterator_step, "getReadValue">;
def RestOp : RuntimePattern<tsllvm_rt_rest, "getStart">;
def SuperSpreadOp : RuntimePattern<tsllvm_rt_super_spread>;
def IteratorDoneOp : RuntimePattern<tsllvm_rt_iterator_done>;
def IteratorCloseOp : RuntimePattern<tsllvm_rt_iterator_close>;
def IteratorCloseAbruptOp : RuntimePattern<tsllvm_rt_iterator_close_abrupt>;
def IteratorCollectOp : RuntimePattern<tsllvm_rt_iterator_collect>;
def StackGuardOp : RuntimePattern<tsllvm_rt_stack_guard>;
def ObjectNewOp : RuntimePattern<tsllvm_rt_object_new>;
def NamespaceNewOp : RuntimePattern<tsllvm_rt_namespace_new>;
def ObjectOwnExportOp : RuntimePattern<tsllvm_rt_object_own_export>;
def ForInOp : RuntimePattern<tsllvm_rt_for_in>;
def ForInNextOp : RuntimePattern<tsllvm_rt_for_in_next>;
def PropertyKeyOp : RuntimePattern<tsllvm_rt_property_key>;
def ObjectDefineOp : RuntimePattern<tsllvm_rt_object_define, "getMode">;
def ObjectDeleteOp : RuntimePattern<tsllvm_rt_object_delete, "getMode">;
def ObjectHasOp : RuntimePattern<tsllvm_rt_object_has>;
def InstanceOfOp : RuntimePattern<tsllvm_rt_instanceof>;
def FrameRefOp : RuntimePattern<tsllvm_rt_frame_ref>;
def NumberUnboxOp : RuntimePattern<tsllvm_rt_number_unbox>;
def NumberBoxOp : RuntimePattern<tsllvm_rt_number_box>;
def GeneratorFunctionOp : RuntimePattern<tsllvm_rt_generator_function>;
def DelegateStepOp : RuntimePattern<tsllvm_rt_delegate_step>;
