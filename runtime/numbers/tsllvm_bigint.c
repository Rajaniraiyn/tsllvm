// Included by tsllvm_rt.c after the shared primitive conversion helpers.
// Magnitudes use normalized, little-endian base-2^32 limbs. Published heap
// values are immutable and follow the runtime's ordinary heap lifetime.
STATIC_STR(s_bigint, "bigint")

#define BIGINT_MAX_BITS (UINT32_C(1) << 30)
#define BIGINT_IMMEDIATE_SIGN (INT64_C(1) << (TSV_POINTER_PAYLOAD_BITS - 1))
#define BIGINT_IMMEDIATE_MAX (BIGINT_IMMEDIATE_SIGN - 1)
#if TSV_USE_JSC
#define BIGINT_IMMEDIATE_TAG TSV_JSC_SMALL_BIGINT
#else
#define BIGINT_IMMEDIATE_TAG TSV_NANBOX_SMALL_BIGINT
#endif

typedef struct {
  tsheapheader header;
  uint32_t count;
  bool negative;
  uint32_t digits[];
} tsbigint;

typedef struct {
  const uint32_t *digits;
  uint32_t count;
  bool negative;
} bigview;

RT_INLINE bool is_small_bigint(tsv value) {
  return RT_LINKED(TSLLVM_LINK_BIGINT) &&
         (value & ~TSV_POINTER_MASK) == BIGINT_IMMEDIATE_TAG;
}

RT_INLINE bool is_bigint(tsv value) {
  if (!RT_LINKED(TSLLVM_LINK_BIGINT))
    return false;
  if (is_small_bigint(value))
    return true;
#if TSV_USE_JSC
  return is_heap_kind(value, TSV_HEAP_BIGINT);
#else
  return (value & ~TSV_POINTER_MASK) == TSV_NANBOX_BIGINT;
#endif
}

RT_INLINE int64_t bigint_small(tsv value) {
  return (int64_t)((value & TSV_POINTER_MASK) ^
                   (uint64_t)BIGINT_IMMEDIATE_SIGN) -
         BIGINT_IMMEDIATE_SIGN;
}

RT_INLINE tsv bigint_immediate(int64_t value) {
  return BIGINT_IMMEDIATE_TAG | ((uint64_t)value & TSV_POINTER_MASK);
}

static tsbigint *as_bigint(tsv value) {
  return (tsbigint *)(uintptr_t)(value & TSV_POINTER_MASK);
}

static bigview bigint_view(tsv value, uint32_t scratch[2]) {
  if (is_small_bigint(value)) {
    int64_t small = bigint_small(value);
    uint64_t magnitude = small < 0 ? -small : small;
    scratch[0] = magnitude;
    scratch[1] = magnitude >> 32;
    return (bigview){scratch, scratch[1] ? 2 : magnitude ? 1 : 0, small < 0};
  }
  tsbigint *big = as_bigint(value);
  return (bigview){big->digits, big->count, big->negative};
}

static uint32_t big_trim(const uint32_t *digits, uint32_t count) {
  while (count && !digits[count - 1])
    count--;
  return count;
}

static uint64_t big_bits(bigview value) {
  return value.count ? (uint64_t)value.count * 32 -
                           __builtin_clz(value.digits[value.count - 1])
                     : 0;
}

static uint32_t *big_buffer(uint32_t count) {
  return xcalloc(count ? count : 1, sizeof(uint32_t));
}

static RT_COLD tsv big_number_error(void) {
  return type_error("Cannot convert a BigInt value to a number");
}

static RT_COLD tsv big_too_large(void) {
  return range_error("Maximum BigInt size exceeded");
}

static tsv big_box(const uint32_t *digits, uint32_t count, bool negative) {
  count = big_trim(digits, count);
  if (count <= 2) {
    uint64_t magnitude = count ? digits[0] : 0;
    if (count == 2)
      magnitude |= (uint64_t)digits[1] << 32;
    if (magnitude <= (uint64_t)BIGINT_IMMEDIATE_MAX + negative) {
      int64_t small = (int64_t)magnitude;
      return bigint_immediate(negative ? -small : small);
    }
  }
  if (big_bits((bigview){digits, count, negative}) > BIGINT_MAX_BITS)
    return big_too_large();
  tsbigint *result =
      heap_alloc_layout(sizeof *result + count * sizeof *digits, HEAP_LEAF);
  *result = (tsbigint){
      .header = {0, 0, TSV_HEAP_BIGINT}, .count = count, .negative = negative};
  memcpy(result->digits, digits, count * sizeof *digits);
  tsv value = (uintptr_t)result;
#if !TSV_USE_JSC
  value |= TSV_NANBOX_BIGINT;
#endif
  return value;
}

static tsv big_finish(uint32_t *digits, uint32_t count, bool negative) {
  tsv result = big_box(digits, count, negative);
  free(digits);
  return result;
}

static tsv big_from_word(uint64_t bits, bool negative) {
  uint64_t magnitude = negative ? -bits : bits;
  if (magnitude <= (uint64_t)BIGINT_IMMEDIATE_MAX + negative) {
    int64_t small = (int64_t)magnitude;
    return bigint_immediate(negative ? -small : small);
  }
  uint32_t digits[] = {(uint32_t)magnitude, (uint32_t)(magnitude >> 32)};
  return big_box(digits, 2, negative);
}

static tsv big_from_i64(int64_t value) {
  return big_from_word((uint64_t)value, value < 0);
}

static tsv big_from_u64(uint64_t value) { return big_from_word(value, false); }

static int big_cmp_mag(bigview a, bigview b) {
  if (a.count != b.count)
    return a.count < b.count ? -1 : 1;
  for (uint32_t i = a.count; i-- > 0;)
    if (a.digits[i] != b.digits[i])
      return a.digits[i] < b.digits[i] ? -1 : 1;
  return 0;
}

static int big_cmp(bigview a, bigview b) {
  if (a.negative != b.negative)
    return a.negative ? -1 : 1;
  return (a.negative ? -1 : 1) * big_cmp_mag(a, b);
}

static uint32_t big_digit(bigview value, uint32_t index) {
  return index < value.count ? value.digits[index] : 0;
}

static uint64_t big_low_magnitude(bigview value) {
  return big_digit(value, 0) | ((uint64_t)big_digit(value, 1) << 32);
}

static void big_add_mag(uint32_t *out, bigview a, bigview b, uint32_t count) {
  uint64_t carry = 0;
  for (uint32_t i = 0; i < count; i++) {
    carry += (uint64_t)big_digit(a, i) + big_digit(b, i);
    out[i] = (uint32_t)carry;
    carry >>= 32;
  }
}

// out can alias a, and |a| must be at least |b|.
static void big_sub_mag(uint32_t *out, bigview a, bigview b) {
  uint64_t borrow = 0;
  for (uint32_t i = 0; i < a.count; i++) {
    uint64_t difference = (uint64_t)a.digits[i] - big_digit(b, i) - borrow;
    out[i] = (uint32_t)difference;
    borrow = difference >> 63;
  }
}

static tsv big_add(bigview a, bigview b) {
  if (!a.count)
    return big_box(b.digits, b.count, b.negative);
  if (!b.count)
    return big_box(a.digits, a.count, a.negative);
  if (a.negative == b.negative) {
    uint32_t count = 1 + (a.count > b.count ? a.count : b.count);
    uint32_t *digits = big_buffer(count);
    big_add_mag(digits, a, b, count);
    return big_finish(digits, count, a.negative);
  }
  if (big_cmp_mag(a, b) < 0) {
    bigview swap = a;
    a = b;
    b = swap;
  }
  uint32_t *digits = big_buffer(a.count);
  big_sub_mag(digits, a, b);
  return big_finish(digits, a.count, a.negative);
}

static bigview big_slice(bigview value, uint32_t start, uint32_t count) {
  if (start >= value.count)
    return (bigview){0};
  if (count > value.count - start)
    count = value.count - start;
  const uint32_t *digits = value.digits + start;
  return (bigview){digits, big_trim(digits, count), false};
}

static void big_accumulate(uint32_t *out, bigview value) {
  uint64_t carry = 0;
  uint32_t i = 0;
  for (; i < value.count; i++) {
    carry += (uint64_t)out[i] + value.digits[i];
    out[i] = (uint32_t)carry;
    carry >>= 32;
  }
  while (carry) {
    carry += out[i];
    out[i++] = (uint32_t)carry;
    carry >>= 32;
  }
}

// The schoolbook/Karatsuba split follows the standard three-product identity.
// See V8 src/bigint/mul-karatsuba.cc, num-bigint src/biguint/multiplication.rs
// and LibTomMath s_mp_mul_karatsuba.c for alternate scratch/block strategies.
static void big_mul_mag(uint32_t *out, bigview a, bigview b) {
  if (!a.count || !b.count)
    return;
  uint32_t shorter = a.count < b.count ? a.count : b.count;
  uint32_t longer = a.count > b.count ? a.count : b.count;
  uint32_t split = longer / 2;
  if (shorter < 48 || shorter <= split) {
    for (uint32_t i = 0; i < a.count; i++) {
      uint64_t carry = 0;
      for (uint32_t j = 0; j < b.count; j++) {
        carry += (uint64_t)a.digits[i] * b.digits[j] + out[i + j];
        out[i + j] = (uint32_t)carry;
        carry >>= 32;
      }
      out[i + b.count] = (uint32_t)carry;
    }
    return;
  }

  bigview a0 = big_slice(a, 0, split), a1 = big_slice(a, split, longer);
  bigview b0 = big_slice(b, 0, split), b1 = big_slice(b, split, longer);
  big_mul_mag(out, a0, b0);
  big_mul_mag(out + 2 * split, a1, b1);
  bigview low =
      big_slice((bigview){out, a0.count + b0.count, false}, 0, 2 * split);
  bigview high = big_slice(
      (bigview){out + 2 * split, a1.count + b1.count, false}, 0, longer * 2);
  uint32_t sum_count = longer - split + 1;
  uint32_t *scratch = big_buffer(sum_count * 4);
  uint32_t *a_sum = scratch, *b_sum = scratch + sum_count;
  uint32_t *middle = scratch + 2 * sum_count;
  big_add_mag(a_sum, a0, a1, sum_count);
  big_add_mag(b_sum, b0, b1, sum_count);
  big_mul_mag(middle, (bigview){a_sum, big_trim(a_sum, sum_count), false},
              (bigview){b_sum, big_trim(b_sum, sum_count), false});
  bigview cross = {middle, sum_count * 2, false};
  big_sub_mag(middle, cross, low);
  big_sub_mag(middle, cross, high);
  cross.count = big_trim(middle, cross.count);
  big_accumulate(out + split, cross);
  free(scratch);
}

static tsv big_mul(bigview a, bigview b) {
  if (!a.count || !b.count)
    return bigint_immediate(0);
  if (big_bits(a) + big_bits(b) - 1 > BIGINT_MAX_BITS)
    return big_too_large();
  uint32_t count = a.count + b.count;
  uint32_t *out = big_buffer(count);
  big_mul_mag(out, a, b);
  return big_finish(out, count, a.negative != b.negative);
}

static uint32_t big_div_digit(uint32_t *out, bigview a, uint32_t divisor) {
  uint64_t remainder = 0;
  for (uint32_t i = a.count; i-- > 0;) {
    uint64_t numerator = (remainder << 32) | a.digits[i];
    out[i] = numerator / divisor;
    remainder = numerator % divisor;
  }
  return (uint32_t)remainder;
}

static uint32_t big_shift_digits(uint32_t *out, bigview a, unsigned shift) {
  uint64_t carry = 0;
  for (uint32_t i = 0; i < a.count; i++) {
    carry |= (uint64_t)a.digits[i] << shift;
    out[i] = (uint32_t)carry;
    carry >>= 32;
  }
  return (uint32_t)carry;
}

static void big_unshift_digits(uint32_t *out, const uint32_t *in,
                               uint32_t count, unsigned shift) {
  uint64_t carry = 0;
  for (uint32_t i = count; i-- > 0;) {
    uint64_t word = (carry << 32) | in[i];
    out[i] = (uint32_t)(word >> shift);
    carry = (uint32_t)word;
  }
}

// Knuth Algorithm D. Normalize the divisor, estimate each quotient digit
// with the top two dividend digits, then correct and subtract. Compare the
// approaches in V8 src/bigint/div-schoolbook.cc and GMP mini-gmp's mpn_div_qr.
static tsv big_div(bigview a, bigview b, bool remainder) {
  if (!b.count)
    return range_error("Division by zero");
  if (big_cmp_mag(a, b) < 0)
    return remainder ? big_box(a.digits, a.count, a.negative)
                     : bigint_immediate(0);

  uint32_t n = b.count, qcount = a.count - n + 1;
  bool negative = remainder ? a.negative : a.negative != b.negative;
  uint32_t *q = big_buffer(qcount);
  if (n == 1) {
    uint32_t rem = big_div_digit(q, a, b.digits[0]);
    if (!remainder)
      return big_finish(q, qcount, negative);
    free(q);
    return big_box(&rem, 1, negative);
  }

  uint32_t *u = big_buffer(a.count + 1), *v = big_buffer(n);
  unsigned shift = __builtin_clz(b.digits[n - 1]);
  u[a.count] = big_shift_digits(u, a, shift);
  big_shift_digits(v, b, shift);
  const uint64_t base = UINT64_C(1) << 32;
  for (uint32_t j = qcount; j-- > 0;) {
    uint64_t numerator = ((uint64_t)u[j + n] << 32) | u[j + n - 1];
    uint64_t guess = numerator / v[n - 1];
    if (guess >= base)
      guess = base - 1;
    uint64_t rem = numerator - guess * v[n - 1];
    while (rem < base && guess * v[n - 2] > (rem << 32) + u[j + n - 2]) {
      guess--;
      rem += v[n - 1];
    }

    uint64_t borrow = 0;
    for (uint32_t i = 0; i < n; i++) {
      uint64_t product = guess * v[i] + borrow;
      uint32_t low = (uint32_t)product;
      borrow = (product >> 32) + (u[j + i] < low);
      u[j + i] -= low;
    }
    bool overestimated = u[j + n] < borrow;
    u[j + n] -= borrow;
    if (overestimated) {
      guess--;
      uint64_t carry = 0;
      for (uint32_t i = 0; i < n; i++) {
        carry += (uint64_t)u[j + i] + v[i];
        u[j + i] = (uint32_t)carry;
        carry >>= 32;
      }
      u[j + n] += carry;
    }
    q[j] = (uint32_t)guess;
  }
  free(v);
  if (remainder) {
    free(q);
    big_unshift_digits(u, u, n, shift);
    return big_finish(u, n, negative);
  }
  free(u);
  return big_finish(q, qcount, negative);
}

static uint32_t big_twos_digit(bigview value, uint32_t index, uint64_t *carry) {
  uint32_t digit = big_digit(value, index);
  if (!value.negative)
    return digit;
  *carry += (uint64_t)~digit;
  digit = (uint32_t)*carry;
  *carry >>= 32;
  return digit;
}

static void big_twos_negate(uint32_t *digits, uint32_t count) {
  uint64_t carry = 1;
  for (uint32_t i = 0; i < count; i++) {
    carry += (uint64_t)~digits[i];
    digits[i] = (uint32_t)carry;
    carry >>= 32;
  }
}

typedef enum {
  BIG_add,
  BIG_sub,
  BIG_mul,
  BIG_div,
  BIG_mod,
  BIG_exp,
  BIG_bitand,
  BIG_bitor,
  BIG_bitxor,
  BIG_shl,
  BIG_sar,
  BIG_shr
} bigop;

static tsv big_bitwise(bigview a, bigview b, bigop op) {
  uint32_t count = 1 + (a.count > b.count ? a.count : b.count);
  uint32_t *out = big_buffer(count);
  uint64_t ac = 1, bc = 1;
  for (uint32_t i = 0; i < count; i++) {
    uint32_t x = big_twos_digit(a, i, &ac), y = big_twos_digit(b, i, &bc);
    out[i] = op == BIG_bitand ? x & y : op == BIG_bitor ? x | y : x ^ y;
  }
  bool negative = out[count - 1] != 0;
  if (negative)
    big_twos_negate(out, count);
  return big_finish(out, count, negative);
}

static tsv big_shift(bigview a, bigview b, bool left) {
  if (!a.count || !b.count)
    return big_box(a.digits, a.count, a.negative);
  left ^= b.negative;
  uint64_t bits = big_bits(a);
  uint64_t shift = b.count > 1 ? UINT64_MAX : b.digits[0];
  if (left && shift > BIGINT_MAX_BITS - bits)
    return big_too_large();
  if (!left && shift >= bits)
    return bigint_immediate(a.negative ? -1 : 0);
  uint32_t words = shift / 32;
  unsigned part = shift % 32;
  if (left) {
    uint32_t count = a.count + words + 1;
    uint32_t *out = big_buffer(count);
    out[count - 1] = big_shift_digits(out + words, a, part);
    return big_finish(out, count, a.negative);
  }
  uint32_t count = a.count - words;
  uint32_t *out = big_buffer(count);
  big_unshift_digits(out, a.digits + words, count, part);
  if (a.negative) {
    bool discarded = part && (a.digits[words] & ((UINT32_C(1) << part) - 1));
    for (uint32_t i = 0; i < words && !discarded; i++)
      discarded = a.digits[i] != 0;
    uint64_t carry = discarded;
    for (uint32_t i = 0; i < count && carry; i++) {
      carry += out[i];
      out[i] = (uint32_t)carry;
      carry >>= 32;
    }
    if (carry) {
      free(out);
      // A carry can only extend the result when the truncated word span is
      // full.
      uint32_t *extended = big_buffer(count + 1);
      extended[count] = 1;
      return big_finish(extended, count + 1, true);
    }
  }
  return big_finish(out, count, a.negative);
}

static tsv big_power(tsv base, bigview a, bigview exponent) {
  if (exponent.negative)
    return range_error("Exponent must be positive");
  if (!exponent.count)
    return bigint_immediate(1);
  uint64_t bits = big_bits(a);
  if (bits <= 1)
    return bigint_immediate(!bits                                    ? 0
                            : a.negative && (exponent.digits[0] & 1) ? -1
                                                                     : 1);
  if (exponent.count > 1 ||
      exponent.digits[0] > (BIGINT_MAX_BITS - 1) / (bits - 1))
    return big_too_large();
  uint32_t e = exponent.digits[0];
  tsv result = bigint_immediate(1);
  for (;;) {
    uint32_t x[2], y[2];
    bigview factor = bigint_view(base, x);
    if (e & 1) {
      result = big_mul(bigint_view(result, y), factor);
      if (result == TSV_EXCEPTION)
        return result;
    }
    e >>= 1;
    if (!e)
      return result;
    base = big_mul(factor, factor);
    if (base == TSV_EXCEPTION)
      return base;
  }
}

static RT_COLD tsv big_mixed(void) {
  return type_error(
      "Cannot mix BigInt and other types, use explicit conversions");
}

RT_INLINE tsv bigint_binary(bigop op, tsv a, tsv b) {
  if (!is_bigint(a) || !is_bigint(b))
    return big_mixed();
  if (op == BIG_shr)
    return type_error("BigInts have no unsigned right shift, use >> instead");
  if (is_small_bigint(a) && is_small_bigint(b)) {
    int64_t x = bigint_small(a), y = bigint_small(b), product;
    switch (op) {
    case BIG_add:
      return big_from_i64(x + y);
    case BIG_sub:
      return big_from_i64(x - y);
    case BIG_mul:
      if (!__builtin_mul_overflow(x, y, &product))
        return big_from_i64(product);
      break;
    case BIG_div:
    case BIG_mod:
      if (!y)
        return range_error("Division by zero");
      return big_from_i64(op == BIG_div ? x / y : x % y);
    case BIG_bitand:
      return bigint_immediate(x & y);
    case BIG_bitor:
      return bigint_immediate(x | y);
    case BIG_bitxor:
      return bigint_immediate(x ^ y);
    case BIG_shl:
    case BIG_sar: {
      bool left = (op == BIG_shl) != (y < 0);
      uint64_t amount = y < 0 ? -y : y;
      if (!left)
        return bigint_immediate(x >> (amount < 63 ? amount : 63));
      if (!x)
        return a;
      if (amount < 63 &&
          !__builtin_mul_overflow(x, INT64_C(1) << amount, &product))
        return big_from_i64(product);
      break;
    }
    default:
      break;
    }
  }
  uint32_t x[2], y[2];
  bigview lhs = bigint_view(a, x), rhs = bigint_view(b, y);
  switch (op) {
  case BIG_sub:
    rhs.negative = rhs.count && !rhs.negative;
    return big_add(lhs, rhs);
  case BIG_add:
    return big_add(lhs, rhs);
  case BIG_mul:
    return big_mul(lhs, rhs);
  case BIG_div:
    return big_div(lhs, rhs, false);
  case BIG_mod:
    return big_div(lhs, rhs, true);
  case BIG_exp:
    return big_power(a, lhs, rhs);
  case BIG_shl:
    return big_shift(lhs, rhs, true);
  case BIG_sar:
    return big_shift(lhs, rhs, false);
  default:
    return big_bitwise(lhs, rhs, op);
  }
}

static tsv bigint_neg(tsv value) {
  if (is_small_bigint(value))
    return big_from_i64(-bigint_small(value));
  tsbigint *big = as_bigint(value);
  return big_box(big->digits, big->count, !big->negative);
}

static bool bigint_equal(tsv a, tsv b) {
  if (a == b)
    return true;
  if (is_small_bigint(a) || is_small_bigint(b))
    return false; // A value that fits in an immediate is always encoded there.
  uint32_t x[2], y[2];
  return big_cmp(bigint_view(a, x), bigint_view(b, y)) == 0;
}

// Power-of-two radix digits can be packed directly, including across limb
// boundaries, instead of multiplying the accumulated magnitude.
static tsv bigint_parse_binary(const uint16_t *begin, const uint16_t *end,
                               unsigned width) {
  uint64_t bits = (uint64_t)(end - begin - 1) * width + 32 -
                  __builtin_clz((unsigned)digit_value(*begin));
  if (bits > BIGINT_MAX_BITS)
    return big_too_large();
  uint32_t count = (bits + 31) / 32;
  uint32_t local[2] = {0};
  uint32_t *digits = count > 2 ? big_buffer(count) : local;
  uint64_t bit = 0;
  while (end != begin) {
    uint64_t digit = digit_value(*--end);
    uint32_t word = bit / 32;
    uint64_t packed = digit << (bit % 32);
    digits[word] |= (uint32_t)packed;
    if (packed >> 32)
      digits[word + 1] |= (uint32_t)(packed >> 32);
    bit += width;
  }
  return digits == local ? big_box(digits, count, false)
                         : big_finish(digits, count, false);
}

static tsv bigint_parse(const uint16_t *p, const uint16_t *end) {
  while (p != end && is_js_ws(*p))
    p++;
  while (p != end && is_js_ws(end[-1]))
    end--;
  if (p == end)
    return bigint_immediate(0);
  bool signed_literal = *p == '+' || *p == '-';
  bool negative = *p == '-';
  if (signed_literal)
    p++;
  unsigned radix = 10;
  if (!signed_literal && end - p > 1 && *p == '0') {
    switch (p[1] | 32) {
    case 'x':
      radix = 16;
      break;
    case 'o':
      radix = 8;
      break;
    case 'b':
      radix = 2;
      break;
    default:
      break;
    }
    if (radix != 10)
      p += 2;
  }
  if (p == end)
    return TSV_UNDEFINED;
  for (const uint16_t *digit = p; digit != end; digit++)
    if ((unsigned)digit_value(*digit) >= radix)
      return TSV_UNDEFINED;
  while (p != end && *p == '0')
    p++;
  if (p == end)
    return bigint_immediate(0);
  if (radix != 10)
    return bigint_parse_binary(p, end, __builtin_ctz(radix));
  if ((uint64_t)(end - p - 1) * 3 >= BIGINT_MAX_BITS)
    return big_too_large();
  uint32_t capacity = (uint32_t)(((uint64_t)(end - p) * 4 + 31) / 32);
  uint32_t local[2] = {0};
  uint32_t *digits = capacity > 2 ? big_buffer(capacity) : local;
  uint32_t count = 0;
  // Nine decimal digits keep each multiply/add in a single 64-bit word.
  while (p != end) {
    uint32_t multiplier = 1, batch = 0;
    do {
      multiplier *= 10;
      batch = batch * 10 + digit_value(*p++);
    } while (p != end && multiplier < 1000000000);
    uint64_t carry = batch;
    for (uint32_t i = 0; i < count; i++) {
      carry += (uint64_t)digits[i] * multiplier;
      digits[i] = (uint32_t)carry;
      carry >>= 32;
    }
    if (carry)
      digits[count++] = (uint32_t)carry;
  }
  tsv value = big_box(digits, count, negative);
  if (digits != local)
    free(digits);
  return value;
}

tsv tsllvm_rt_bigint_lit(tsv *cache, const char *bytes, uint64_t len) {
  if (*cache)
    return *cache;
  uint16_t local[128];
  if (len > SIZE_MAX / sizeof(uint16_t))
    fatal("out of memory");
  uint16_t *digits = len <= sizeof local / sizeof *local
                         ? local
                         : xrealloc(NULL, len * sizeof *digits);
  for (size_t i = 0; i < len; i++)
    digits[i] = (uint8_t)bytes[i];
  tsv value = bigint_parse(digits, digits + len);
  if (digits != local)
    free(digits);
  if (value == TSV_UNDEFINED)
    fatal("invalid BigInt literal in compiler IR");
  if (value != TSV_EXCEPTION)
    *cache = value;
  return value;
}

static const char big_alphabet[] = "0123456789abcdefghijklmnopqrstuvwxyz";

static tsstr *bigint_string_binary(bigview big, unsigned width,
                                   bool temporary) {
  uint32_t count = (big_bits(big) + width - 1) / width;
  uint32_t length = count + big.negative;
  if (length > TSLLVM_MAX_STRING_LENGTH) {
    range_error("Invalid string length");
    return NULL;
  }
  tsstr *text = str_alloc_flat(length, temporary);
  if (big.negative)
    text->units[0] = '-';
  uint32_t mask = (1u << width) - 1;
  for (uint32_t i = 0; i < count; i++) {
    uint64_t bit = (uint64_t)i * width;
    uint32_t word = bit / 32, shift = bit % 32;
    uint64_t digits = big.digits[word];
    if (shift + width > 32)
      digits |= (uint64_t)big_digit(big, word + 1) << 32;
    text->units[length - i - 1] = big_alphabet[(digits >> shift) & mask];
  }
  return text;
}

static tsstr *bigint_string_flat(tsv value, uint32_t radix, bool temporary) {
  if (is_small_bigint(value) && radix == 10) {
    char decimal[24];
    int len = snprintf(decimal, sizeof decimal, "%lld",
                       (long long)bigint_small(value));
    return str_from_ascii_flat(decimal, len, temporary);
  }
  uint32_t local[2];
  bigview big = bigint_view(value, local);
  if (!big.count)
    return str_from_ascii_flat("0", 1, temporary);
  if (!(radix & (radix - 1)))
    return bigint_string_binary(big, __builtin_ctz(radix), temporary);
  uint32_t *digits = big_buffer(big.count);
  memcpy(digits, big.digits, big.count * sizeof *digits);
  big.digits = digits;
  size_t capacity = big_bits(big) + 1;
  char *buffer = xrealloc(NULL, capacity);
  size_t index = capacity;
  uint32_t chunk_base = radix, chunk_size = 1;
  while (chunk_base <= UINT32_MAX / radix) {
    chunk_base *= radix;
    chunk_size++;
  }
  while (big.count) {
    uint32_t chunk = big_div_digit(digits, big, chunk_base);
    big.count = big_trim(digits, big.count);
    for (uint32_t i = 0; i < chunk_size && (chunk || big.count); i++) {
      buffer[--index] = big_alphabet[chunk % radix];
      chunk /= radix;
    }
  }
  if (big.negative)
    buffer[--index] = '-';
  size_t length = capacity - index;
  tsstr *result = NULL;
  if (length > TSLLVM_MAX_STRING_LENGTH)
    range_error("Invalid string length");
  else
    result = str_from_ascii_flat(buffer + index, length, temporary);
  free(buffer);
  free(digits);
  return result;
}

static tsstr *bigint_string(tsv value, uint32_t radix) {
  return bigint_string_flat(value, radix, false);
}

// The integer part of any finite Number occupies at most 1024 bits. Extract
// it exactly so comparing around 2^53 (and fractional Numbers) never rounds
// the BigInt to double.
static bigview big_double_view(double number, uint32_t digits[32]) {
  int exponent;
  double normalized = frexp(fabs(number), &exponent);
  if (exponent <= 0 || number == 0)
    return (bigview){0};
  uint64_t significand = (uint64_t)ldexp(normalized, 53);
  int shift = exponent - 53;
  if (shift < 0) {
    significand >>= -shift;
    shift = 0;
  }
  unsigned word = shift / 32, bits = shift % 32;
  digits[word] = (uint32_t)(significand << bits);
  if (word + 1 < 32)
    digits[word + 1] = bits ? (uint32_t)(significand >> (32 - bits))
                            : (uint32_t)(significand >> 32);
  if (bits && word + 2 < 32)
    digits[word + 2] = (uint32_t)(significand >> (64 - bits));
  return (bigview){digits, (uint32_t)(exponent + 31) / 32, number < 0};
}

// Round the integer once, using the discarded bits to break ties to even.
static double bigint_to_double(tsv value) {
  if (is_small_bigint(value))
    return (double)bigint_small(value);

  uint32_t scratch[2];
  bigview big = bigint_view(value, scratch);
  uint64_t bits = big_bits(big);
  if (bits > 1024)
    return big.negative ? -INFINITY : INFINITY;

  unsigned drop = bits > 53 ? bits - 53 : 0;
  unsigned word = drop / 32, shift = drop % 32;
  unsigned __int128 top = 0;
  for (unsigned i = big.count; i > word; i--)
    top = (top << 32) | big.digits[i - 1];
  uint64_t mantissa = top >> shift;
  if (drop) {
    unsigned guard = drop - 1;
    unsigned lower_word = guard / 32, lower_bit = guard % 32;
    uint32_t lower = big.digits[lower_word];
    uint32_t half = UINT32_C(1) << lower_bit;
    if (lower & half) {
      bool sticky = (lower & (half - 1)) != 0;
      for (unsigned i = 0; i < lower_word && !sticky; i++)
        sticky = big.digits[i] != 0;
      if (sticky || (mantissa & 1))
        mantissa++;
    }
  }
  double number = ldexp((double)mantissa, drop);
  return big.negative ? -number : number;
}

enum { BIG_UNORDERED = 2, BIG_COMPARE_EXCEPTION = 3 };

static int bigint_compare(tsv a, tsv b) {
  bool reversed = !is_bigint(a);
  tsv integer = reversed ? b : a, other = reversed ? a : b;
  if (is_str(other)) {
    tsstr *str = as_str(other);
    other = bigint_parse(str->units, str->units + str->len);
    if (other == TSV_UNDEFINED)
      return BIG_UNORDERED;
    if (other == TSV_EXCEPTION)
      return BIG_COMPARE_EXCEPTION;
  }
  uint32_t x[2], y[2];
  bigview lhs = bigint_view(integer, x);
  int cmp;
  if (is_bigint(other)) {
    cmp = big_cmp(lhs, bigint_view(other, y));
  } else {
    double number = to_number(other);
    if (isnan(number))
      return BIG_UNORDERED;
    if (isinf(number))
      cmp = number < 0 ? 1 : -1;
    else {
      uint32_t digits[32] = {0};
      cmp = big_cmp(lhs, big_double_view(number, digits));
      if (!cmp && trunc(number) != number)
        cmp = number < 0 ? 1 : -1;
    }
  }
  return reversed ? -cmp : cmp;
}
