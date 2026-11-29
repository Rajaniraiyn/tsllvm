// Bridge the host compiler's encoding-neutral constants to the same JS
// operations and formatter used in native programs.

static tsv box_constant(ts_constant constant) {
  switch (constant.kind) {
  case TS_CONSTANT_UNDEFINED:
    return TSV_UNDEFINED;
  case TS_CONSTANT_NULL:
    return TSV_NULL;
  case TS_CONSTANT_BOOLEAN:
    return from_bool(constant.number != 0);
  case TS_CONSTANT_NUMBER:
    return from_d(constant.number);
  case TS_CONSTANT_STRING:
    return from_str(
        str_from_wtf8((const uint8_t *)constant.bytes, constant.len));
  default:
    return TSV_EXCEPTION;
  }
}

static ts_constant unbox_constant(tsv value) {
  if (is_str(value)) {
    tsstr *s = as_str(value);
    char *bytes = xrealloc(NULL, (size_t)s->len * 3 + 1);
    size_t len = encode_units(s->units, s->len, bytes, false);
    return (ts_constant){
        .kind = TS_CONSTANT_STRING, .bytes = bytes, .len = len};
  }
  if (is_num(value))
    return (ts_constant){.kind = TS_CONSTANT_NUMBER, .number = to_d(value)};
  if (value == TSV_TRUE || value == TSV_FALSE)
    return (ts_constant){.kind = TS_CONSTANT_BOOLEAN,
                         .number = value == TSV_TRUE};
  if (value == TSV_NULL)
    return (ts_constant){.kind = TS_CONSTANT_NULL};
  if (value == TSV_UNDEFINED)
    return (ts_constant){.kind = TS_CONSTANT_UNDEFINED};
  return (ts_constant){.kind = TS_CONSTANT_INVALID};
}

ts_constant tsllvm_const_eval(const char *op, ts_constant lhs,
                              ts_constant rhs) {
  tsv a = box_constant(lhs);
  tsv b = box_constant(rhs);
  tsv value = TSV_EXCEPTION;
  if (b == TSV_EXCEPTION) {
    static const struct {
      const char *name;
      tsv (*eval)(tsv);
    } unary[] = {
#define UNARY(name) {#name, tsllvm_rt_unary_##name}
        UNARY(neg),    UNARY(plus),      UNARY(not),      UNARY(bitnot),
        UNARY(typeof), UNARY(tonumeric), UNARY(tostring),
#undef UNARY
    };
    for (size_t i = 0; i < sizeof unary / sizeof *unary; i++) {
      if (strcmp(op, unary[i].name) == 0) {
        value = unary[i].eval(a);
        break;
      }
    }
  } else {
    static const struct {
      const char *name;
      tsv (*eval)(tsv, tsv);
    } binary[] = {
#define BINARY(name) {#name, tsllvm_rt_binary_##name}
        BINARY(add),   BINARY(sub),    BINARY(mul), BINARY(div), BINARY(mod),
        BINARY(exp),   BINARY(lt),     BINARY(gt),  BINARY(le),  BINARY(ge),
        BINARY(eq),    BINARY(ne),     BINARY(seq), BINARY(sne), BINARY(bitand),
        BINARY(bitor), BINARY(bitxor), BINARY(shl), BINARY(sar), BINARY(shr),
#undef BINARY
    };
    for (size_t i = 0; i < sizeof binary / sizeof *binary; i++) {
      if (strcmp(op, binary[i].name) == 0) {
        value = binary[i].eval(a, b);
        break;
      }
    }
  }
  ts_constant result = unbox_constant(value);
  pending_exception = TSV_HOLE;
  release_constants();
  return result;
}

char *tsllvm_console_format(enum ts_console_method method,
                            const ts_constant *args, size_t count,
                            size_t *len) {
  tsv *values = count ? xrealloc(NULL, count * sizeof(tsv)) : NULL;
  for (size_t i = 0; i < count; i++)
    values[i] = box_constant(args[i]);

  char *bytes = NULL;
  *len = 0;
  if (console_has_line(method, values, count)) {
    CONSOLE_LINE(line);
    format_console(&line, method, values, count);
    bytes = xrealloc(NULL, line.len * 3 + 1);
    *len = encode_units(line.units, line.len, bytes, true);
    bytes[(*len)++] = '\n';
    dispose_line(&line);
  }
  free(values);
  release_constants();
  return bytes;
}

ts_constant tsllvm_math_const_eval(uint64_t id, const ts_constant *args,
                                   size_t count) {
  tsv (*evaluate)(const tsv *, uint64_t) = NULL;
  switch (id) {
#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define MATH_METHOD(name, arity, policy, entry, llvm)                          \
  case INTR_Math_##name:                                                       \
    evaluate = tsllvm_rt_math_##name;                                          \
    break;
#include "tsllvm_intrinsics.def"
#undef MATH_METHOD
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
  }
  if (!evaluate || id == INTR_Math_random)
    return (ts_constant){0};

  tsv *values = count ? xrealloc(NULL, count * sizeof *values) : NULL;
  for (size_t i = 0; i < count; i++)
    values[i] = box_constant(args[i]);
  tsv value;
  if (id == INTR_Math_pow) {
    double base = to_d(math_convert_arg(values, count, 0));
    double exponent = to_d(math_convert_arg(values, count, 1));
    double result;
    // The generated executable can use a different libm or CPU dispatch.
    value =
        js_pow_exact(base, exponent, &result) ? from_d(result) : TSV_EXCEPTION;
  } else {
    value = evaluate(values, count);
  }
  free(values);
  ts_constant result = unbox_constant(value);
  pending_exception = TSV_HOLE;
  release_constants();
  return result;
}
