// Included after native function and property support.

static tsv bigint_conversion_error(unsigned error, tsv value) {
  bool number = error == RANGE_ERROR;
  tsstr *text = diagnostic_value(value);
  const char *prefix = number ? "The number " : "Cannot convert ";
  const char *suffix =
      number ? " cannot be converted to a BigInt because it is not an integer"
             : " to a BigInt";
  tsstr *start = str_concat(ascii(prefix), text);
  tsstr *message = start ? str_concat(start, ascii(suffix)) : NULL;
  if (!message)
    return TSV_EXCEPTION;
  tsllvm_rt_error_constructor(error);
  tsllvm_rt_raise(make_error(error, from_str(message), TSV_UNDEFINED));
  return TSV_EXCEPTION;
}

static tsv bigint_convert(tsv value, bool allow_number) {
  value = number_primitive(value);
  if (value == TSV_EXCEPTION || is_bigint(value))
    return value;
  if (value == TSV_TRUE || value == TSV_FALSE)
    return bigint_immediate(value == TSV_TRUE);
  if (is_str(value)) {
    tsstr *str = as_str(value);
    tsv result = bigint_parse(str->units, str->units + str->len);
    return result == TSV_UNDEFINED
               ? bigint_conversion_error(SYNTAX_ERROR, value)
               : result;
  }
  if (allow_number && is_num(value)) {
    double number = to_d(value);
    if (!isfinite(number) || trunc(number) != number)
      return bigint_conversion_error(RANGE_ERROR, value);
    uint32_t digits[32] = {0};
    bigview big = big_double_view(number, digits);
    return big_box(big.digits, big.count, big.negative);
  }
  return bigint_conversion_error(TYPE_ERROR, value);
}

static tsv bigint_call(tsv self __attribute__((unused)),
                       tsv receiver __attribute__((unused)), const tsv *args,
                       uint64_t n, tsv new_target __attribute__((unused))) {
  return bigint_convert(tsllvm_rt_arg(args, n, 0), true);
}

static tsv bigint_nbits(const tsv *args, uint64_t n, bool signed_result) {
  double number;
  if (!numeric_value(tsllvm_rt_arg(args, n, 0), &number))
    return TSV_EXCEPTION;
  number = isnan(number) ? 0 : trunc(number);
  if (number < 0 || number > MAX_SAFE_LENGTH)
    return big_error("RangeError",
                     "Invalid value: not (convertible to) a safe integer");
  uint64_t bits = (uint64_t)number;
  tsv value = bigint_convert(tsllvm_rt_arg(args, n, 1), false);
  if (value == TSV_EXCEPTION)
    return value;

  uint32_t scratch[2];
  bigview big = bigint_view(value, scratch);
  if (!bits || !big.count)
    return bigint_immediate(0);
  uint64_t input_bits = big_bits(big);
  if ((!big.negative && !signed_result && bits >= input_bits) ||
      (signed_result && bits > input_bits))
    return value;
  if (bits > BIGINT_MAX_BITS)
    return big_too_large();

  uint32_t count = (bits + 31) / 32;
  unsigned part = bits % 32;
  uint32_t mask = part ? (UINT32_C(1) << part) - 1 : UINT32_MAX;
  uint32_t local[2], *out = count <= 2 ? local : big_buffer(count);
  uint64_t carry = 1;
  for (uint32_t i = 0; i < count; i++)
    out[i] = big_twos_digit(big, i, &carry);
  out[count - 1] &= mask;
  bool negative =
      signed_result && (out[count - 1] & (UINT32_C(1) << ((bits - 1) % 32)));
  if (negative) {
    big_twos_negate(out, count);
    out[count - 1] &= mask;
  }
  return out == local ? big_box(out, count, negative)
                      : big_finish(out, count, negative);
}

#define BIGINT_N_METHOD(name, signed_result)                                   \
  static tsv name(tsv self __attribute__((unused)),                            \
                  tsv receiver __attribute__((unused)), const tsv *args,       \
                  uint64_t n, tsv new_target __attribute__((unused))) {        \
    return bigint_nbits(args, n, signed_result);                               \
  }
BIGINT_N_METHOD(bigint_as_int_n, true)
BIGINT_N_METHOD(bigint_as_uint_n, false)
#undef BIGINT_N_METHOD

static tsv bigint_to_string(tsv self __attribute__((unused)), tsv receiver,
                            const tsv *args, uint64_t n,
                            tsv new_target __attribute__((unused))) {
  receiver = unbox(receiver);
  if (!is_bigint(receiver))
    return big_error(
        "TypeError",
        "BigInt.prototype.toString requires that 'this' be a BigInt");
  double radix = 10;
  tsv option = tsllvm_rt_arg(args, n, 0);
  if (option != TSV_UNDEFINED) {
    if (!numeric_value(option, &radix))
      return TSV_EXCEPTION;
    radix = trunc(radix);
    if (!(radix >= 2 && radix <= 36))
      return big_error("RangeError",
                       "toString() radix argument must be between 2 and 36");
  }
  tsstr *text = bigint_string(receiver, (uint32_t)radix);
  return text ? from_str(text) : TSV_EXCEPTION;
}

static tsv bigint_value_of(tsv self __attribute__((unused)), tsv receiver,
                           const tsv *args __attribute__((unused)),
                           uint64_t n __attribute__((unused)),
                           tsv new_target __attribute__((unused))) {
  receiver = unbox(receiver);
  if (!is_bigint(receiver))
    return big_error(
        "TypeError",
        "BigInt.prototype.valueOf requires that 'this' be a BigInt");
  return receiver;
}
