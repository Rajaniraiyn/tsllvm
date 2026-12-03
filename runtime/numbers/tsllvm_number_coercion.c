// Number coercion after the primitive conversion and BigInt helpers.
#define MAX_SAFE_LENGTH UINT64_C(9007199254740991)

static tsv number_primitive(tsv value) {
  return is_object(value) ? object_to_primitive(value, false, false) : value;
}

static bool numeric_primitive(tsv value) {
  if (value == TSV_EXCEPTION)
    return false;
  if (is_symbol(value)) {
    type_error("Cannot convert a Symbol value to a number");
    return false;
  }
  return true;
}

static bool numeric_value(tsv value, double *result) {
  value = number_primitive(value);
  if (is_bigint(value)) {
    big_number_error();
    return false;
  }
  if (!numeric_primitive(value))
    return false;
  *result = to_number(value);
  return true;
}

RT_INLINE double integer_or_zero(double number) {
  return isnan(number) ? 0 : trunc(number);
}

// A relative index: ToIntegerOrInfinity, with negative values counted back
// from `length`. The result is not clamped.
static double relative_index(double number, double length) {
  number = integer_or_zero(number);
  return number < 0 ? number + length : number;
}

// A relative index argument clamped to [0, length].
static bool relative_position(tsv value, uint64_t length, uint64_t *index) {
  double number;
  if (!numeric_value(value, &number))
    return false;
  *index = (uint64_t)fmin(fmax(relative_index(number, (double)length), 0),
                          (double)length);
  return true;
}

static bool to_length(tsv value, uint64_t *length) {
  double number;
  if (!numeric_value(value, &number))
    return false;
  *length = number > 0 ? (uint64_t)fmin(number, MAX_SAFE_LENGTH) : 0;
  return true;
}

tsv tsllvm_rt_unary_plus(tsv a) {
  double number;
  return numeric_value(a, &number) ? from_d(number) : TSV_EXCEPTION;
}
