STATIC_STR(stack_location_end, ")")
STATIC_STR(stack_location_start, " (")
STATIC_STR(stack_type_separator, ".")
STATIC_STR(stack_alias_start, " [as ")
STATIC_STR(stack_alias_end, "]")
STATIC_STR(stack_immediate_method, "_onImmediate")
STATIC_STR(stack_new_prefix, "new ")
STATIC_STR(stack_async_prefix, "async ")
STATIC_STR(stack_at_prefix, "    at ")
STATIC_STR(stack_anonymous, "<anonymous>")
STATIC_STR(stack_eval_location, ", <anonymous>")

static bool stack_accessor_name(const tsstr *name) {
  return name->len > 4 && (name->units[0] == 'g' || name->units[0] == 's') &&
         name->units[1] == 'e' && name->units[2] == 't' &&
         name->units[3] == ' ';
}

static tsv stack_format_source_frame(const uint8_t *site, tsv name, tsv type,
                                     tsv method, bool bare) {
  const char *file = stack_site_file(site);
  uint32_t flags = tsllvm_source_read_u32(site + TSLLVM_STACK_FLAGS);
  bool constructor = (flags & TSLLVM_STACK_CONSTRUCTOR) != 0;
  if (constructor && !is_str(name))
    name = from_str(stack_anonymous());
  bool aliased_name = is_str(name);
  if (!aliased_name && is_str(method))
    name = str_eq(as_str(method), stack_immediate_method())
               ? from_str(stack_anonymous())
               : method;
  char coordinates[24];
  size_t coordinates_len = (size_t)snprintf(
      coordinates, sizeof(coordinates), ":%" PRIu32 ":%" PRIu32,
      tsllvm_source_read_u32(site + TSLLVM_STACK_LINE),
      tsllvm_source_read_u32(site + TSLLVM_STACK_COLUMN));
  tsstr_builder text = {0};
  bool named = is_str(name) && as_str(name)->len != 0;
  bool qualify = named && !constructor &&
                 !(flags & TSLLVM_STACK_COMMONJS_ENTRY) && is_str(type) &&
                 !stack_accessor_name(as_str(name));
  bool alias = qualify && aliased_name && is_str(method) &&
               !str_eq(as_str(name), as_str(method));
  bool ok =
      (bare || str_builder_append_string(&text, stack_at_prefix())) &&
      (!(flags & TSLLVM_STACK_ASYNC) ||
       str_builder_append_string(&text, stack_async_prefix())) &&
      (!constructor || str_builder_append_string(&text, stack_new_prefix())) &&
      (!qualify ||
       (str_builder_append_string(&text, as_str(type)) &&
        str_builder_append_string(&text, stack_type_separator()))) &&
      (!named || str_builder_append_string(&text, as_str(name))) &&
      (!alias || (str_builder_append_string(&text, stack_alias_start()) &&
                  str_builder_append_string(&text, as_str(method)) &&
                  str_builder_append_string(&text, stack_alias_end()))) &&
      (!named || str_builder_append_string(&text, stack_location_start())) &&
      str_builder_append_string(
          &text, *file ? str_from_wtf8((const uint8_t *)file, strlen(file))
                       : stack_anonymous()) &&
      (!(flags & TSLLVM_STACK_EVAL) || (flags & TSLLVM_STACK_EVAL_SOURCE_URL) ||
       str_builder_append_string(&text, stack_eval_location())) &&
      (!*file || str_builder_append_string(
                     &text, str_from_ascii(coordinates, coordinates_len))) &&
      (!named || str_builder_append_string(&text, stack_location_end()));
  return str_builder_finish(&text, ok);
}

STATIC_STR(call_site_key, "[[CallSiteInfo]]")
STATIC_STR(call_site_function_key, "[[CallSiteFunction]]")
STATIC_STR(call_site_index_key, "[[CallSitePromiseIndex]]")
STATIC_STR(call_site_name_key, "[[CallSiteName]]")
STATIC_STR(call_site_type_key, "[[CallSiteType]]")
STATIC_STR(call_site_method_key, "[[CallSiteMethod]]")
STATIC_STR(call_site_toplevel_key, "[[CallSiteToplevel]]")
STATIC_STR(call_site_receiver_key, "[[CallSiteReceiver]]")
STATIC_STR(call_site_prototype_key, "[[CallSitePrototype]]")

// Source records outlive the native frames that published them.
typedef struct {
  const uint8_t *site;
  tsv function;
  tsv receiver;
  tsv name;
  tsv type;
  tsv method;
  uint32_t promise_index;
  bool toplevel;
} tsstack_snapshot_frame;

static const uint8_t *call_site_record(tsv receiver, const char *method) {
  if (is_object(receiver) && !is_proxy(receiver)) {
    tsprivate *slot = find_private(as_object(receiver)->private_elements,
                                   TSV_UNDEFINED, call_site_key());
    if (slot)
      return slot->call_site;
  }
  PROPERTY_ERROR(ascii("CallSite method "), ascii(method),
                 ascii(" expects CallSite as receiver"));
  return NULL;
}

static tsv call_site_file(const uint8_t *site) {
  const char *file = stack_site_file(site);
  return *file ? from_str(str_from_wtf8((const uint8_t *)file, strlen(file)))
               : TSV_NULL;
}

static bool call_site_has_flag(const uint8_t *site, uint32_t flag) {
  return (tsllvm_source_read_u32(site + TSLLVM_STACK_FLAGS) & flag) != 0;
}

static tsv call_site_coordinate(const uint8_t *site, size_t offset,
                                uint32_t absent) {
  uint32_t coordinate = tsllvm_source_read_u32(site + offset);
  return coordinate == absent ? TSV_NULL : from_d(coordinate);
}

static tsv call_site_value(tsv receiver, tsstr *key) {
  tsprivate *slot =
      find_private(as_object(receiver)->private_elements, TSV_UNDEFINED, key);
  return slot ? slot->value : TSV_UNDEFINED;
}

static tsv call_site_promise_index(tsv receiver) {
  tsv index = call_site_value(receiver, call_site_index_key());
  return index == TSV_UNDEFINED ? TSV_NULL : index;
}

static tsv call_site_name(tsv receiver, const uint8_t *site) {
  tsv name = call_site_value(receiver, call_site_name_key());
  return name == TSV_UNDEFINED ? stack_site_name(site) : name;
}

static tsv call_site_type(tsv receiver, const uint8_t *site) {
  tsv type = call_site_value(receiver, call_site_type_key());
  if (type != TSV_UNDEFINED)
    return type;
  return stack_site_is_combinator(site) ? from_str(ascii("Promise")) : TSV_NULL;
}

static tsv call_site_method(tsv receiver) {
  tsv method = call_site_value(receiver, call_site_method_key());
  return method == TSV_UNDEFINED ? TSV_NULL : method;
}

static tsv call_site_string(tsv receiver, const uint8_t *site) {
  tsv index = call_site_promise_index(receiver);
  return is_num(index)
             ? format_promise_frame(site, (uint32_t)to_d(index), true)
             : stack_format_source_frame(site, call_site_name(receiver, site),
                                         call_site_type(receiver, site),
                                         call_site_method(receiver), true);
}

#define CALL_SITE_METHODS(METHOD)                                              \
  METHOD(getColumnNumber, call_site_coordinate(site, TSLLVM_STACK_COLUMN, 0))  \
  METHOD(getEnclosingColumnNumber,                                             \
         call_site_coordinate(site, TSLLVM_STACK_ENCLOSING_COLUMN, 0))         \
  METHOD(getEnclosingLineNumber,                                               \
         call_site_coordinate(site, TSLLVM_STACK_ENCLOSING_LINE, 0))           \
  METHOD(getEvalOrigin, call_site_has_flag(site, TSLLVM_STACK_EVAL)            \
                            ? call_site_file(site)                             \
                            : TSV_UNDEFINED)                                   \
  METHOD(getFileName, call_site_has_flag(site, TSLLVM_STACK_EVAL)              \
                          ? TSV_UNDEFINED                                      \
                          : call_site_file(site))                              \
  METHOD(getFunction, call_site_value(receiver, call_site_function_key()))     \
  METHOD(getFunctionName, tsllvm_source_read_u32(site + TSLLVM_STACK_FLAGS) &  \
                                  TSLLVM_STACK_COMMONJS_ENTRY                  \
                              ? TSV_NULL                                       \
                              : call_site_name(receiver, site))                \
  METHOD(getLineNumber, call_site_coordinate(site, TSLLVM_STACK_LINE, 0))      \
  METHOD(getMethodName, call_site_method(receiver))                            \
  METHOD(getPosition,                                                          \
         call_site_coordinate(site, TSLLVM_STACK_POSITION, UINT32_MAX))        \
  METHOD(getPromiseIndex, call_site_promise_index(receiver))                   \
  METHOD(getScriptNameOrSourceURL,                                             \
         !call_site_has_flag(site, TSLLVM_STACK_EVAL) ||                       \
                 call_site_has_flag(site, TSLLVM_STACK_EVAL_SOURCE_URL)        \
             ? call_site_file(site)                                            \
             : TSV_UNDEFINED)                                                  \
  METHOD(getThis, call_site_value(receiver, call_site_receiver_key()))         \
  METHOD(getTypeName, call_site_type(receiver, site))                          \
  METHOD(isAsync,                                                              \
         from_bool(tsllvm_source_read_u32(site + TSLLVM_STACK_FLAGS) &         \
                   TSLLVM_STACK_ASYNC))                                        \
  METHOD(isConstructor,                                                        \
         from_bool(tsllvm_source_read_u32(site + TSLLVM_STACK_FLAGS) &         \
                   TSLLVM_STACK_CONSTRUCTOR))                                  \
  METHOD(isEval, from_bool(call_site_has_flag(site, TSLLVM_STACK_EVAL)))       \
  METHOD(isNative, TSV_FALSE)                                                  \
  METHOD(isPromiseAll,                                                         \
         from_bool(tsllvm_source_read_u32(site + TSLLVM_STACK_FLAGS) &         \
                   TSLLVM_STACK_PROMISE_ALL))                                  \
  METHOD(isToplevel,                                                           \
         from_bool(call_site_value(receiver, call_site_toplevel_key()) !=      \
                   TSV_FALSE))                                                 \
  METHOD(toString, call_site_string(receiver, site))

#define CALL_SITE_METHOD(name, value)                                          \
  static tsv call_site_##name(tsv self, tsv receiver, const tsv *args,         \
                              uint64_t count, NATIVE_NEW_TARGET) {             \
    (void)self;                                                                \
    (void)args;                                                                \
    (void)count;                                                               \
    const uint8_t *site = call_site_record(receiver, #name);                   \
    return site ? (value) : TSV_EXCEPTION;                                     \
  }
CALL_SITE_METHODS(CALL_SITE_METHOD)
#undef CALL_SITE_METHOD

static tsv call_site_construct(tsv self, tsv receiver, const tsv *args,
                               uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  (void)args;
  (void)count;
  type_error("Not supported");
  return TSV_EXCEPTION;
}

static tsprivate *call_site_prototype_slot(void) {
  tsobject *owner = as_object(error_constructor(ERROR));
  return find_private(owner->private_elements, TSV_UNDEFINED,
                      call_site_prototype_key());
}

static tsv make_call_site_prototype(void) {
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  tsv constructor = native(call_site_construct, "CallSite", 0);
  as_function(constructor)->construct = call_site_construct;
  init_function(constructor);
  define(as_object(constructor), key_prototype(), prototype, 0);
  define(as_object(prototype), key_constructor(), constructor,
         WRITABLE | CONFIGURABLE);
#define CALL_SITE_METHOD(name, value)                                          \
  define(as_object(prototype), ascii(#name),                                   \
         native(call_site_##name, #name, 0), 0);
  CALL_SITE_METHODS(CALL_SITE_METHOD)
#undef CALL_SITE_METHOD
  tsobject *owner = as_object(error_constructor(ERROR));
  add_private(&owner->private_elements, TSV_UNDEFINED,
              call_site_prototype_key(), PRIVATE_FIELD, prototype);
  return prototype;
}

#undef CALL_SITE_METHODS

static void store_call_site_value(tsprivate **slots, tsstr *key, tsv value) {
  if (value != TSV_UNDEFINED && value != TSV_NULL)
    add_private(slots, TSV_UNDEFINED, key, PRIVATE_FIELD, value);
}

static tsv make_call_site(tsv prototype, const tsstack_snapshot_frame *entry) {
  tsv frame = object_new(prototype, TSV_HEAP_OBJECT);
  tsprivate **slots = &as_object(frame)->private_elements;
  tsprivate *slot = add_private(slots, TSV_UNDEFINED, call_site_key(),
                                PRIVATE_CALL_SITE, TSV_UNDEFINED);
  slot->call_site = entry->site;
  if (entry->function != TSV_UNDEFINED)
    add_private(slots, TSV_UNDEFINED, call_site_function_key(), PRIVATE_FIELD,
                entry->function);
  if (entry->receiver != TSV_UNDEFINED)
    add_private(slots, TSV_UNDEFINED, call_site_receiver_key(), PRIVATE_FIELD,
                entry->receiver);
  store_call_site_value(slots, call_site_name_key(), entry->name);
  store_call_site_value(slots, call_site_type_key(), entry->type);
  store_call_site_value(slots, call_site_method_key(), entry->method);
  if (!entry->toplevel)
    store_call_site_value(slots, call_site_toplevel_key(), TSV_FALSE);
  if (entry->promise_index != UINT32_MAX)
    add_private(slots, TSV_UNDEFINED, call_site_index_key(), PRIVATE_FIELD,
                from_d(entry->promise_index));
  return frame;
}
