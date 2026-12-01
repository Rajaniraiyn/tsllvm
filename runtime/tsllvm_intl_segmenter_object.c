// Included after the shared Segmenter operations.
typedef void *(*intl_segment_open_fn)(const char *, int32_t, const uint16_t *,
                                      int32_t);
typedef int32_t (*intl_segment_next_fn)(void *, int32_t, int32_t *);
typedef void (*intl_segment_close_fn)(void *);

static struct {
  intl_canonicalizer canonicalize;
  intl_locale_resolver resolve;
  intl_segment_find_locale_fn find;
  intl_locale_support supports;
  intl_segment_open_fn open;
  intl_segment_next_fn next;
  intl_segment_close_fn close;
} intl_segmenter_provider;

typedef struct {
  tsobject object;
  tsv input;
  void *cursor;
  int32_t granularity;
} tssegment_iterator;

static const char segmenter_locale_slot[] = "Intl.Segmenter.locale";
static const char segmenter_mode_slot[] = "Intl.Segmenter.granularity";
static const char segments_input_slot[] = "Intl.Segments.input";
static const char segment_iterator_slot[] = "Intl.SegmentIterator.cursor";

static void init_intl_segmenter(void);

static tsv segmenter_receiver_error(tsv receiver, const char *method) {
  tsstr *description = intl_value_description(receiver);
  if (description)
    PROPERTY_ERROR(ascii("Method "), ascii(method),
                   ascii(" called on incompatible receiver "), description);
  return TSV_EXCEPTION;
}

static void segment_iterator_close(tssegment_iterator *iterator) {
  if (iterator->cursor) {
    intl_segmenter_provider.close(iterator->cursor);
    iterator->cursor = NULL;
    iterator->input = TSV_UNDEFINED;
  }
}

static tsv segment_iterator_next(tsv self, tsv receiver, const tsv *args,
                                 uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  if (!intl_private_slot(receiver, segment_iterator_slot))
    return segmenter_receiver_error(receiver,
                                    "%SegmentIterator.prototype%.next");
  tssegment_iterator *iterator = (tssegment_iterator *)as_object(receiver);
  if (!iterator->cursor)
    return iterator_result(TSV_UNDEFINED, true);
  int32_t boundaries[2];
  int32_t kind = intl_segmenter_provider.next(
      iterator->cursor, iterator->granularity, boundaries);
  if (kind == TSLLVM_SEGMENT_DONE) {
    segment_iterator_close(iterator);
    return iterator_result(TSV_UNDEFINED, true);
  }
  tsv value = segmenter_record(iterator->input, iterator->granularity, kind,
                               boundaries);
  return value == TSV_EXCEPTION ? value : iterator_result(value, false);
}

static tsv segments_iterate(tsv self, tsv receiver, const tsv *args,
                            uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  tsv input = intl_private_value(receiver, segments_input_slot);
  if (input == TSV_UNDEFINED)
    return segmenter_receiver_error(receiver,
                                    "%SegmentIsPrototype%[@@iterator]");
  tsstr *text = as_str(input);
  tsv locale = intl_private_value(receiver, segmenter_locale_slot);
  int32_t granularity =
      (int32_t)to_d(intl_private_value(receiver, segmenter_mode_slot));
  char *tag = copy_intl_locale(locale);
  if (!tag || text->len > INT32_MAX) {
    free(tag);
    return range_error("ICU error");
  }
  void *cursor =
      intl_segmenter_provider.open(tag, granularity, text->units, text->len);
  free(tag);
  if (!cursor)
    return range_error("ICU error");
  tssegment_iterator *iterator =
      heap_alloc_layout(sizeof *iterator, HEAP_INTL_SEGMENT_ITERATOR);
  *iterator = (tssegment_iterator){
      .object = {.header = {0, 0, TSV_HEAP_OBJECT},
                 .properties = {.prototype = REALM_STATE(
                                    intl_segment_iterator_prototype)}},
      .input = input,
      .cursor = cursor,
      .granularity = granularity,
  };
  tsv result = boxed_object(iterator);
  set_intl_private_slot(result, segment_iterator_slot, TSV_TRUE);
  return result;
}

static tsv segments_containing(tsv self, tsv receiver, const tsv *args,
                               uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  tsv input = intl_private_value(receiver, segments_input_slot);
  if (input == TSV_UNDEFINED)
    return segmenter_receiver_error(receiver,
                                    "%Segments.prototype%.containing");
  return tsllvm_rt_intl_segment_containing(
      intl_segmenter_provider.find,
      intl_private_value(receiver, segmenter_locale_slot),
      intl_private_value(receiver, segmenter_mode_slot), input,
      tsllvm_rt_arg(args, count, 0));
}

static tsv segmenter_segment(tsv self, tsv receiver, const tsv *args,
                             uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  tsv locale = intl_private_value(receiver, segmenter_locale_slot);
  if (locale == TSV_UNDEFINED)
    return segmenter_receiver_error(receiver,
                                    "Intl.Segmenter.prototype.segment");
  tsv input = tsllvm_rt_unary_tostring(tsllvm_rt_arg(args, count, 0));
  if (input == TSV_EXCEPTION)
    return input;
  tsv result =
      object_new(REALM_STATE(intl_segments_prototype), TSV_HEAP_OBJECT);
  set_intl_private_slot(result, segments_input_slot, input);
  set_intl_private_slot(result, segmenter_locale_slot, locale);
  set_intl_private_slot(result, segmenter_mode_slot,
                        intl_private_value(receiver, segmenter_mode_slot));
  return result;
}

static tsv segmenter_resolved(tsv self, tsv receiver, const tsv *args,
                              uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)count;
  tsv locale = intl_private_value(receiver, segmenter_locale_slot);
  if (locale == TSV_UNDEFINED)
    return segmenter_receiver_error(receiver,
                                    "Intl.Segmenter.prototype.resolvedOptions");
  int32_t mode =
      (int32_t)to_d(intl_private_value(receiver, segmenter_mode_slot));
  tsv result = object_new(object_prototype, TSV_HEAP_OBJECT);
  define(as_object(result), ascii("locale"), locale, DATA_PROPERTY);
  define(as_object(result), ascii("granularity"),
         from_str(ascii(segmenter_choices[mode])), DATA_PROPERTY);
  return result;
}

static tsv segmenter_supported(tsv self, tsv receiver, const tsv *args,
                               uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  return tsllvm_rt_intl_supported_locales(
      intl_segmenter_provider.canonicalize, intl_segmenter_provider.supports,
      "Intl.Segmenter.supportedLocalesOf", tsllvm_rt_arg(args, count, 0),
      tsllvm_rt_arg(args, count, 1));
}

static tsv segmenter_call(tsv self, tsv receiver, const tsv *args,
                          uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  (void)args;
  (void)count;
  return type_error("Constructor Intl.Segmenter requires 'new'");
}

static tsv segmenter_construct(tsv self, tsv receiver, const tsv *args,
                               uint64_t count, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv prototype = LAZY_CONSTRUCTOR_PROTOTYPE(
      new_target, intl_segmenter_prototype, init_intl_segmenter);
  if (prototype == TSV_EXCEPTION)
    return prototype;
  tsv granularity;
  tsv locale = tsllvm_rt_intl_segment_configure(
      intl_segmenter_provider.canonicalize, intl_segmenter_provider.resolve,
      tsllvm_rt_arg(args, count, 0), tsllvm_rt_arg(args, count, 1),
      &granularity);
  if (locale == TSV_EXCEPTION)
    return locale;
  tsv result = object_new(prototype, TSV_HEAP_OBJECT);
  set_intl_private_slot(result, segmenter_locale_slot, locale);
  set_intl_private_slot(result, segmenter_mode_slot, granularity);
  return result;
}

static void init_intl_segmenter(void) {
  if (REALM_STATE(intl_segmenter_constructor))
    return;
  init_intrinsics();
  tsv prototype = object_new(object_prototype, TSV_HEAP_OBJECT);
  REALM_STATE(intl_segmenter_prototype) = prototype;
  tsv constructor = builtin_constructor(segmenter_call, segmenter_construct,
                                        "Segmenter", 0, prototype);
  REALM_STATE(intl_segmenter_constructor) = constructor;
  install_builtin_method(constructor, "supportedLocalesOf", segmenter_supported,
                         1);
  install_builtin_method(prototype, "resolvedOptions", segmenter_resolved, 0);
  install_builtin_method(prototype, "segment", segmenter_segment, 1);
  define(as_object(prototype), well_known_toStringTag(),
         from_str(ascii("Intl.Segmenter")), CONFIGURABLE);

  tsv segments = object_new(object_prototype, TSV_HEAP_OBJECT);
  REALM_STATE(intl_segments_prototype) = segments;
  install_builtin_method(segments, "containing", segments_containing, 1);
  define(as_object(segments), well_known_iterator(),
         native(segments_iterate, "[Symbol.iterator]", 0),
         WRITABLE | CONFIGURABLE);

  tsv iterator = object_new(builtin_IteratorPrototype, TSV_HEAP_OBJECT);
  REALM_STATE(intl_segment_iterator_prototype) = iterator;
  install_builtin_method(iterator, "next", segment_iterator_next, 0);
  define(as_object(iterator), well_known_toStringTag(),
         from_str(ascii("Segmenter String Iterator")), CONFIGURABLE);
}

tsv tsllvm_rt_intl_segmenter_value(intl_canonicalizer canonicalize,
                                   intl_locale_resolver resolve,
                                   intl_segment_find_locale_fn find,
                                   intl_locale_support supports,
                                   intl_segment_open_fn open,
                                   intl_segment_next_fn next,
                                   intl_segment_close_fn close) {
  intl_segmenter_provider.canonicalize = canonicalize;
  intl_segmenter_provider.resolve = resolve;
  intl_segmenter_provider.find = find;
  intl_segmenter_provider.supports = supports;
  intl_segmenter_provider.open = open;
  intl_segmenter_provider.next = next;
  intl_segmenter_provider.close = close;
  init_intl_segmenter();
  return REALM_STATE(intl_segmenter_constructor);
}
