// Included with typed-array storage. Coercion can detach or resize the
// buffer, so obtain a byte address only after revalidating the view.
typedef enum {
  ATOMIC_LOAD,
  ATOMIC_STORE,
  ATOMIC_ADD,
  ATOMIC_SUB,
  ATOMIC_AND,
  ATOMIC_OR,
  ATOMIC_XOR,
  ATOMIC_EXCHANGE,
  ATOMIC_COMPARE_EXCHANGE,
} tsatomic_op;

static bool atomic_element_type(tselement_type type) {
  return type != BIN_UINT8_CLAMPED && type != BIN_FLOAT16 &&
         type != BIN_FLOAT32 && type != BIN_FLOAT64;
}

static tsv atomic_invalid_view(tsv value, tsview *view) {
  if (view)
    return PROPERTY_ERROR(ascii("[object "), ascii(typed_array_name(view)),
                          ascii("] is not an integer typed array."));
  return PROPERTY_ERROR(diagnostic_value(value),
                        ascii(" is not an integer typed array."));
}

static tsv atomic_coerce(tselement_type type, tsv value) {
  if (binary_bigint_type(type))
    return bigint_convert(value, false);
  double number;
  if (!numeric_value(value, &number))
    return TSV_EXCEPTION;
  number = integer_or_zero(number);
  return from_d(number == 0 ? 0 : number);
}

#define ATOMIC_WIDTH(type)                                                     \
  do {                                                                         \
    type *cell = (type *)address;                                              \
    type before = (type)expected;                                              \
    type after = (type)value;                                                  \
    switch (op) {                                                              \
    case ATOMIC_LOAD:                                                          \
      return __atomic_load_n(cell, __ATOMIC_SEQ_CST);                          \
    case ATOMIC_STORE:                                                         \
      __atomic_store_n(cell, after, __ATOMIC_SEQ_CST);                         \
      return 0;                                                                \
    case ATOMIC_ADD:                                                           \
      return __atomic_fetch_add(cell, after, __ATOMIC_SEQ_CST);                \
    case ATOMIC_SUB:                                                           \
      return __atomic_fetch_sub(cell, after, __ATOMIC_SEQ_CST);                \
    case ATOMIC_AND:                                                           \
      return __atomic_fetch_and(cell, after, __ATOMIC_SEQ_CST);                \
    case ATOMIC_OR:                                                            \
      return __atomic_fetch_or(cell, after, __ATOMIC_SEQ_CST);                 \
    case ATOMIC_XOR:                                                           \
      return __atomic_fetch_xor(cell, after, __ATOMIC_SEQ_CST);                \
    case ATOMIC_EXCHANGE:                                                      \
      return __atomic_exchange_n(cell, after, __ATOMIC_SEQ_CST);               \
    case ATOMIC_COMPARE_EXCHANGE:                                              \
      __atomic_compare_exchange_n(cell, &before, after, false,                 \
                                  __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);         \
      return before;                                                           \
    }                                                                          \
  } while (0)

static uint64_t atomic_access_bytes(tsatomic_op op, uint8_t *address,
                                    unsigned size, uint64_t expected,
                                    uint64_t value) {
  switch (size) {
  case 1:
    ATOMIC_WIDTH(uint8_t);
    break;
  case 2:
    ATOMIC_WIDTH(uint16_t);
    break;
  case 4:
    ATOMIC_WIDTH(uint32_t);
    break;
  case 8:
    ATOMIC_WIDTH(uint64_t);
    break;
  }
  abort();
}

#undef ATOMIC_WIDTH

static tsv atomic_access(const tsv *args, uint64_t count, tsatomic_op op,
                         const char *name) {
  tsv target = tsllvm_rt_arg(args, count, 0);
  if (!has_object_kind(target, TSV_HEAP_TYPED_ARRAY))
    return atomic_invalid_view(target, NULL);
  tsview *view = (tsview *)as_object(target);
  uint64_t length;
  if (!view_byte_length(view, &length))
    return view_invalid_error(name);
  tselement_type type = view->type;
  if (!atomic_element_type(type))
    return atomic_invalid_view(target, view);
  unsigned size = binary_element_size(type);
  uint64_t index;
  if (!binary_index(tsllvm_rt_arg(args, count, 1), &index,
                    "Invalid atomic access index"))
    return TSV_EXCEPTION;
  if (index >= length / size)
    return range_error("Invalid atomic access index");

  tsv value = TSV_UNDEFINED;
  uint64_t expected = 0;
  if (op == ATOMIC_COMPARE_EXCHANGE) {
    tsv comparison = atomic_coerce(type, tsllvm_rt_arg(args, count, 2));
    if (comparison == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    expected = binary_encode(type, comparison);
  }
  if (op != ATOMIC_LOAD) {
    value = atomic_coerce(
        type,
        tsllvm_rt_arg(args, count, op == ATOMIC_COMPARE_EXCHANGE ? 3 : 2));
    if (value == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
  if (!view_byte_length(view, &length) || index >= length / size)
    return view_invalid_error(name);
  uint64_t bits = op == ATOMIC_LOAD ? 0 : binary_encode(type, value);
  uint64_t before = atomic_access_bytes(op, typed_array_address(view, index),
                                        size, expected, bits);
  return op == ATOMIC_STORE ? value : binary_decode(type, before);
}

#define ATOMIC_METHOD(method, op, name)                                        \
  static tsv atomics_##method(tsv self, tsv receiver, const tsv *args,         \
                              uint64_t count,                                  \
                              tsv new_target __attribute__((unused))) {        \
    (void)self;                                                                \
    (void)receiver;                                                            \
    return atomic_access(args, count, op, "Atomics." name);                    \
  }

ATOMIC_METHOD(load, ATOMIC_LOAD, "load")
ATOMIC_METHOD(store, ATOMIC_STORE, "store")
ATOMIC_METHOD(add, ATOMIC_ADD, "add")
ATOMIC_METHOD(sub, ATOMIC_SUB, "sub")
ATOMIC_METHOD(and, ATOMIC_AND, "and")
ATOMIC_METHOD(or, ATOMIC_OR, "or")
ATOMIC_METHOD(xor, ATOMIC_XOR, "xor")
ATOMIC_METHOD(exchange, ATOMIC_EXCHANGE, "exchange")
// V8 uses the Atomics.store name for invalid compareExchange views.
ATOMIC_METHOD(compare_exchange, ATOMIC_COMPARE_EXCHANGE, "store")

#undef ATOMIC_METHOD

static tsv atomics_is_lock_free(tsv self, tsv receiver, const tsv *args,
                                uint64_t count,
                                tsv new_target __attribute__((unused))) {
  (void)self;
  (void)receiver;
  double size;
  if (!numeric_value(tsllvm_rt_arg(args, count, 0), &size))
    return TSV_EXCEPTION;
  return from_bool((size == 1 && __atomic_always_lock_free(1, 0)) ||
                   (size == 2 && __atomic_always_lock_free(2, 0)) ||
                   size == 4 || (size == 8 && __atomic_always_lock_free(8, 0)));
}

static tsv atomics_pause(tsv self, tsv receiver, const tsv *args,
                         uint64_t count,
                         tsv new_target __attribute__((unused))) {
  (void)self;
  (void)receiver;
  tsv hint = tsllvm_rt_arg(args, count, 0);
  if (hint != TSV_UNDEFINED) {
    double n = is_num(hint) ? to_d(hint) : NAN;
    if (!isfinite(n) || n != trunc(n))
      return type_error(
          "Atomics.pause argument must be undefined or an integer");
  }
#if defined(__i386__) || defined(__x86_64__)
  __builtin_ia32_pause();
#elif defined(__arm__) || defined(__aarch64__)
  __asm__ volatile("yield");
#endif
  return TSV_UNDEFINED;
}
