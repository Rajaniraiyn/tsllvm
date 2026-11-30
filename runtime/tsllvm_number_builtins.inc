// Included by tsllvm_core_builtins.inc.

static tsv number_radix_string(double value, unsigned radix) {
  static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
  // At radix 2, a double needs at most 1024 integer or 1074 fraction digits.
  char buffer[2176];
  char *point = buffer + 1088;
  char *begin = point, *end = point;
  double magnitude = fabs(value);
  double integer = floor(magnitude);
  double fraction = magnitude - integer;
  double tolerance =
      fmax((nextafter(magnitude, INFINITY) - magnitude) * 0.5, 0x1p-1074);
  if (fraction >= tolerance) {
    *end++ = '.';
    while (fraction >= tolerance) {
      double scaled = fraction * radix;
      unsigned digit = (unsigned)scaled;
      *end++ = digits[digit];
      fraction = scaled - digit;
      tolerance *= radix;
      bool round_up = fraction > 0.5 || (fraction == 0.5 && (digit & 1));
      if (!round_up || fraction + tolerance <= 1)
        continue;
      while (--end != point) {
        unsigned next = (unsigned)digit_value(*end) + 1;
        if (next < radix) {
          *end++ = digits[next];
          break;
        }
      }
      if (end == point)
        integer++;
      break;
    }
  }
  while (integer / radix >= 0x1p53) {
    integer /= radix;
    *--begin = '0';
  }
  do {
    double low = fmod(integer, radix);
    *--begin = digits[(unsigned)low];
    integer = (integer - low) / radix;
  } while (integer > 0);
  if (value < 0)
    *--begin = '-';
  return from_str(str_from_ascii(begin, (size_t)(end - begin)));
}

static tsv number_parse_int(tsv self, tsv receiver, const tsv *args, uint64_t n,
                            NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsstr *source = to_string(tsllvm_rt_arg(args, n, 0));
  if (!source)
    return TSV_EXCEPTION;
  tsv radix = tsllvm_rt_unary_plus(tsllvm_rt_arg(args, n, 1));
  if (radix == TSV_EXCEPTION)
    return radix;
  return from_d(parse_int(source, to_int32(to_d(radix))));
}

static tsv number_parse_float(tsv self, tsv receiver, const tsv *args,
                              uint64_t n, NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsstr *source = to_string(tsllvm_rt_arg(args, n, 0));
  return source ? from_d(parse_float(source)) : TSV_EXCEPTION;
}

static void define_number_constants(tsv number) {
  static const struct {
    const char *key;
    double value;
  } constants[] = {
      {"EPSILON", 0x1p-52},
      {"MAX_SAFE_INTEGER", 9007199254740991.0},
      {"MIN_SAFE_INTEGER", -9007199254740991.0},
      {"MAX_VALUE", 0x1.fffffffffffffp1023},
      {"MIN_VALUE", 0x1p-1074},
      {"NaN", NAN},
      {"NEGATIVE_INFINITY", -INFINITY},
      {"POSITIVE_INFINITY", INFINITY},
  };
  for (unsigned i = 0; i < sizeof constants / sizeof *constants; i++)
    define(as_object(number), ascii(constants[i].key),
           from_d(constants[i].value), 0);
}

// Every finite binary64 magnitude is an integer times a power of two. Multiply
// by powers of five for negative exponents to get its exact decimal digits.
typedef struct {
  char digits[800];
  int count, point;
} exact_decimal;

static void exact_digits(double value, exact_decimal *out) {
  uint64_t bits;
  memcpy(&bits, &value, sizeof bits);
  uint64_t mantissa = bits & ((UINT64_C(1) << 52) - 1);
  int exponent = (int)(bits >> 52);
  int scale = -1074;
  if (exponent) {
    mantissa |= UINT64_C(1) << 52;
    scale = exponent - 1075;
  }
  if (!mantissa) {
    out->digits[0] = '0';
    out->count = out->point = 1;
    return;
  }
  while (scale < 0 && !(mantissa & 1)) {
    mantissa >>= 1;
    scale++;
  }

  const uint32_t base = 1000000000;
  uint32_t limbs[90] = {(uint32_t)(mantissa % base),
                        (uint32_t)(mantissa / base)};
  int limbs_used = limbs[1] ? 2 : 1;
  unsigned multiplier = scale < 0 ? 5 : 2;
  for (int i = 0; i < abs(scale); i++) {
    uint64_t carry = 0;
    for (int j = 0; j < limbs_used; j++) {
      uint64_t product = (uint64_t)limbs[j] * multiplier + carry;
      limbs[j] = product % base;
      carry = product / base;
    }
    if (carry)
      limbs[limbs_used++] = (uint32_t)carry;
  }
  int count =
      snprintf(out->digits, sizeof out->digits, "%u", limbs[--limbs_used]);
  while (limbs_used)
    count += snprintf(out->digits + count, sizeof out->digits - count, "%09u",
                      limbs[--limbs_used]);
  out->count = count;
  out->point = count + (scale < 0 ? scale : 0);
}

// ECMA-262 chooses the larger integer at a tie. The digits here are exact,
// so the first discarded digit is sufficient even at an exact midpoint.
static void round_digits(exact_decimal *value, int keep) {
  if (keep >= value->count)
    return;
  if (keep <= 0) {
    bool up = !keep && value->digits[0] >= '5';
    value->digits[0] = up ? '1' : '0';
    value->count = 1;
    value->point = up ? value->point + 1 : 1;
    return;
  }
  bool up = value->digits[keep] >= '5';
  value->count = keep;
  if (!up)
    return;
  int i = keep;
  while (i && value->digits[i - 1] == '9')
    value->digits[--i] = '0';
  if (i) {
    value->digits[i - 1]++;
  } else {
    value->digits[0] = '1';
    value->point++;
  }
}

static char decimal_digit(const exact_decimal *value, int index) {
  return index < 0 || index >= value->count ? '0' : value->digits[index];
}

typedef enum { FIXED, PRECISION, EXPONENTIAL } number_format_mode;

static tsv decimal_method(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          number_format_mode mode) {
  tsv number = number_value(self, receiver, NULL, 0, TSV_UNDEFINED);
  if (number == TSV_EXCEPTION)
    return number;
  double value = to_d(number);
  tsv argument = tsllvm_rt_arg(args, n, 0);
  if (mode == PRECISION && argument == TSV_UNDEFINED)
    return tsllvm_rt_unary_tostring(number);
  tsv numeric =
      argument == TSV_UNDEFINED ? from_d(0) : tsllvm_rt_unary_plus(argument);
  if (numeric == TSV_EXCEPTION)
    return numeric;
  double digits = to_d(numeric);
  digits = isnan(digits) ? 0 : trunc(digits);
  if (!isfinite(value) && mode != FIXED)
    return tsllvm_rt_unary_tostring(number);
  if (!(digits >= (mode == PRECISION ? 1 : 0) && digits <= 100)) {
    const char *errors[] = {
        "toFixed() digits argument must be between 0 and 100",
        "toPrecision() argument must be between 1 and 100",
        "toExponential() argument must be between 0 and 100",
    };
    const char *error = errors[mode];
    tsllvm_rt_throw_error("RangeError", 10, error, strlen(error));
    return TSV_EXCEPTION;
  }
  double magnitude = fabs(value);
  if (mode == FIXED && (!isfinite(value) || magnitude >= 1e21))
    return tsllvm_rt_unary_tostring(number);

  exact_decimal exact;
  int places = (int)digits;
  if (mode == EXPONENTIAL && argument == TSV_UNDEFINED) {
    decimal shortest = {.d = {'0'}, .k = 1, .n = 1};
    if (magnitude != 0)
      shortest_decimal(magnitude, &shortest);
    exact.count = shortest.k;
    exact.point = shortest.n;
    memcpy(exact.digits, shortest.d, shortest.k);
    places = exact.count - 1;
  } else {
    exact_digits(magnitude, &exact);
    int keep =
        mode == FIXED ? exact.point + places : places + (mode == EXPONENTIAL);
    round_digits(&exact, keep);
  }

  char result[128];
  char *end = result;
  if (value < 0)
    *end++ = '-';
  if (mode == EXPONENTIAL ||
      (mode == PRECISION && (exact.point <= -6 || exact.point > places))) {
    int fraction = mode == PRECISION ? places - 1 : places;
    *end++ = exact.digits[0];
    if (fraction)
      *end++ = '.';
    for (int i = 1; i <= fraction; i++)
      *end++ = decimal_digit(&exact, i);
    end += snprintf(end, (size_t)(result + sizeof result - end), "e%+d",
                    exact.point - 1);
  } else {
    if (exact.point <= 0)
      *end++ = '0';
    for (int i = 0; i < exact.point; i++)
      *end++ = decimal_digit(&exact, i);
    int fraction = mode == PRECISION ? places - exact.point : places;
    if (fraction)
      *end++ = '.';
    for (int i = 0; i < fraction; i++)
      *end++ = decimal_digit(&exact, i + exact.point);
  }
  return from_str(str_from_ascii(result, (size_t)(end - result)));
}

#define DECIMAL_METHOD(name, mode)                                             \
  static tsv number_##name(tsv self, tsv receiver, const tsv *args,            \
                           uint64_t n, NATIVE_NEW_TARGET) {                    \
    return decimal_method(self, receiver, args, n, mode);                      \
  }
DECIMAL_METHOD(fixed, FIXED)
DECIMAL_METHOD(precision, PRECISION)
DECIMAL_METHOD(exponential, EXPONENTIAL)
#undef DECIMAL_METHOD

#ifndef TSLLVM_CONSOLE_COMPILER
static tsv global_is_finite(tsv self, tsv receiver, const tsv *args, uint64_t n,
                            NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv number = tsllvm_rt_unary_plus(tsllvm_rt_arg(args, n, 0));
  return number == TSV_EXCEPTION ? number : from_bool(isfinite(to_d(number)));
}

static tsv global_is_nan(tsv self, tsv receiver, const tsv *args, uint64_t n,
                         NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv number = tsllvm_rt_unary_plus(tsllvm_rt_arg(args, n, 0));
  return number == TSV_EXCEPTION ? number : from_bool(isnan(to_d(number)));
}
#endif
