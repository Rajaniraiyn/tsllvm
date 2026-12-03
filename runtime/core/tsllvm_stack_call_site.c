STATIC_STR(call_site_key, "[[CallSiteInfo]]")
STATIC_STR(call_site_function_key, "[[CallSiteFunction]]")
STATIC_STR(call_site_index_key, "[[CallSitePromiseIndex]]")
STATIC_STR(call_site_receiver_key, "[[CallSiteReceiver]]")
STATIC_STR(call_site_prototype_key, "[[CallSitePrototype]]")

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

static tsv call_site_function_name(const uint8_t *site) {
  uint32_t length = tsllvm_source_read_u32(site + TSLLVM_STACK_NAME_LENGTH);
  return length ? from_str(str_from_wtf8(site + TSLLVM_STACK_NAME, length))
                : TSV_NULL;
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

static tsv call_site_string(tsv receiver, const uint8_t *site) {
  tsv index = call_site_promise_index(receiver);
  return is_num(index) ? format_promise_frame(site, (uint32_t)to_d(index), true)
                       : tsllvm_rt_stack_format_frame(site, true);
}

#define CALL_SITE_METHODS(METHOD)                                              \
  METHOD(getColumnNumber, call_site_coordinate(site, TSLLVM_STACK_COLUMN, 0))  \
  METHOD(getEnclosingColumnNumber,                                             \
         call_site_coordinate(site, TSLLVM_STACK_ENCLOSING_COLUMN, 0))         \
  METHOD(getEnclosingLineNumber,                                               \
         call_site_coordinate(site, TSLLVM_STACK_ENCLOSING_LINE, 0))           \
  METHOD(getFileName, call_site_file(site))                                    \
  METHOD(getFunction, call_site_value(receiver, call_site_function_key()))     \
  METHOD(getFunctionName, call_site_function_name(site))                       \
  METHOD(getLineNumber, call_site_coordinate(site, TSLLVM_STACK_LINE, 0))      \
  METHOD(getPosition,                                                          \
         call_site_coordinate(site, TSLLVM_STACK_POSITION, UINT32_MAX))        \
  METHOD(getPromiseIndex, call_site_promise_index(receiver))                   \
  METHOD(getScriptNameOrSourceURL, call_site_file(site))                       \
  METHOD(getThis, call_site_value(receiver, call_site_receiver_key()))         \
  METHOD(getTypeName, stack_site_is_combinator(site)                           \
                          ? from_str(ascii("Promise"))                         \
                          : TSV_NULL)                                          \
  METHOD(isAsync,                                                              \
         from_bool(tsllvm_source_read_u32(site + TSLLVM_STACK_FLAGS) &         \
                   TSLLVM_STACK_ASYNC))                                        \
  METHOD(isConstructor,                                                        \
         from_bool(tsllvm_source_read_u32(site + TSLLVM_STACK_FLAGS) &         \
                   TSLLVM_STACK_CONSTRUCTOR))                                  \
  METHOD(isPromiseAll,                                                         \
         from_bool(tsllvm_source_read_u32(site + TSLLVM_STACK_FLAGS) &         \
                   TSLLVM_STACK_PROMISE_ALL))                                  \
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

static tsv make_call_site(tsv prototype, const uint8_t *site, tsv function,
                          tsv receiver, uint32_t promise_index) {
  tsv frame = object_new(prototype, TSV_HEAP_OBJECT);
  tsprivate *slot =
      add_private(&as_object(frame)->private_elements, TSV_UNDEFINED,
                  call_site_key(), PRIVATE_CALL_SITE, TSV_UNDEFINED);
  slot->call_site = site;
  if (function != TSV_UNDEFINED)
    add_private(&as_object(frame)->private_elements, TSV_UNDEFINED,
                call_site_function_key(), PRIVATE_FIELD, function);
  if (receiver != TSV_UNDEFINED)
    add_private(&as_object(frame)->private_elements, TSV_UNDEFINED,
                call_site_receiver_key(), PRIVATE_FIELD, receiver);
  if (promise_index != UINT32_MAX)
    add_private(&as_object(frame)->private_elements, TSV_UNDEFINED,
                call_site_index_key(), PRIVATE_FIELD, from_d(promise_index));
  return frame;
}
