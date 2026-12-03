#include "../core/tsllvm_scratch.h"
#include "tsllvm_fdlibm.h"
#include "tsllvm_math_internal.h"

#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#ifdef __linux__
#include <sys/random.h>
#endif

static double math_round(double x) {
  if (!isfinite(x) || x == 0 || fabs(x) >= 0x1p52)
    return x;
  // Adding 0.5 first can move a number just below a tie onto the tie.
  double below = floor(x);
  return copysign(x - below >= 0.5 ? below + 1 : below, x);
}

static double math_sign(double x) {
  return x == 0 || isnan(x) ? x : copysign(1, x);
}

static double math_fround(double x) { return (double)(float)x; }

static double math_f16round(double x) {
  double magnitude = fabs(x);
  if (isnan(x) || magnitude == 0)
    return x;
  if (magnitude >= 65520)
    return copysign(INFINITY, x);

  // Round directly from binary64 to avoid a second rounding through binary32.
  int exponent;
  frexp(magnitude, &exponent);
  int shift = exponent < -13 ? 24 : 11 - exponent;
  double scaled = scalbn(magnitude, shift);
  double units = floor(scaled);
  double fraction = scaled - units;
  if (fraction > 0.5 || (fraction == 0.5 && ((uint32_t)units & 1)))
    units++;
  return copysign(scalbn(units, -shift), x);
}

static double math_clz32(double x) {
  uint32_t bits = (uint32_t)tsllvm_rt_number_to_int32(x);
  return bits ? __builtin_clz(bits) : 32;
}

static double math_imul(double x, double y) {
  uint32_t product = (uint32_t)tsllvm_rt_number_to_int32(x) *
                     (uint32_t)tsllvm_rt_number_to_int32(y);
  return product < UINT32_C(0x80000000) ? (double)product : product - 0x1p32;
}

static double math_max(double *values, uint64_t count) {
  double best = -INFINITY;
  for (uint64_t i = 0; i < count; i++) {
    double value = values[i];
    if (isnan(value))
      return value;
    if (value > best || (value == 0 && best == 0 && !signbit(value)))
      best = value;
  }
  return best;
}

static double math_min(double *values, uint64_t count) {
  double best = INFINITY;
  for (uint64_t i = 0; i < count; i++) {
    double value = values[i];
    if (isnan(value))
      return value;
    if (value < best || (value == 0 && best == 0 && signbit(value)))
      best = value;
  }
  return best;
}

static double math_hypot(double *values, uint64_t count) {
  if (count == 1)
    return fabs(values[0]);

  bool nan = false;
  double max = 0;
  for (uint64_t i = 0; i < count; i++) {
    values[i] = fabs(values[i]);
    nan |= isnan(values[i]);
    if (values[i] > max)
      max = values[i];
  }
  if (isinf(max))
    return INFINITY;
  if (nan)
    return NAN;
  if (max == 0)
    return 0;

  double sum = 0, compensation = 0;
  for (uint64_t i = 0; i < count; i++) {
    double normalized = values[i] / max;
    double summand = normalized * normalized - compensation;
    double next = sum + summand;
    compensation = (next - sum) - summand;
    sum = next;
  }
  return sqrt(sum) * max;
}

// The sequence and refill order follow V8 MathRandom in Node v26.13.1.
static uint64_t random_state[2];
static double random_cache[64];
static unsigned random_remaining;

static uint64_t random_seed_hash(uint64_t hash) {
  hash ^= hash >> 33;
  hash *= UINT64_C(0xff51afd7ed558ccd);
  hash ^= hash >> 33;
  hash *= UINT64_C(0xc4ceb9fe1a85ec53);
  return hash ^ (hash >> 33);
}

static bool random_seed_from_host(uint64_t *seed) {
#ifdef __linux__
  size_t filled = 0;
  while (filled < sizeof *seed) {
    ssize_t count =
        getrandom((uint8_t *)seed + filled, sizeof *seed - filled, 0);
    if (count < 0 && errno == EINTR)
      continue;
    if (count <= 0)
      break;
    filled += (size_t)count;
  }
  if (filled == sizeof *seed)
    return true;
#endif
  // Keep the device path for hosts where getrandom is unavailable.
  FILE *entropy = fopen("/dev/urandom", "rb");
  if (!entropy)
    return false;
  bool ok = fread(seed, sizeof *seed, 1, entropy) == 1;
  fclose(entropy);
  return ok;
}

static bool init_random(void) {
  uint64_t seed = 0;
  const char *option = getenv("TSLLVM_RANDOM_SEED");
  if (option && *option) {
    char *end;
    errno = 0;
    long long number = strtoll(option, &end, 10);
    if (errno == 0 && *end == '\0')
      seed = (uint64_t)number;
  }
  if (!seed && !random_seed_from_host(&seed))
    return false;
  random_state[0] = random_seed_hash(seed);
  random_state[1] = random_seed_hash(~seed);
  return true;
}

static tsv math_random(void) {
  if (!random_remaining) {
    if (!random_state[0] && !random_state[1] && !init_random()) {
      const char message[] = "Math.random could not read system entropy";
      tsllvm_rt_throw_error("Error", sizeof("Error") - 1, message,
                            sizeof message - 1);
      return TSV_EXCEPTION;
    }
    for (unsigned i = 0; i < sizeof random_cache / sizeof *random_cache; i++) {
      uint64_t x = random_state[0];
      uint64_t y = random_state[1];
      random_state[0] = y;
      x ^= x << 23;
      x ^= x >> 17;
      x ^= y;
      x ^= y >> 26;
      random_state[1] = x;
      random_cache[i] = (double)((x + y) >> 11) * 0x1p-53;
    }
    random_remaining = sizeof random_cache / sizeof *random_cache;
  }
  return tsllvm_rt_number_box(random_cache[--random_remaining]);
}

tsv math_convert_arg(const tsv *args, uint64_t count, uint64_t index) {
  return tsllvm_rt_unary_plus(tsllvm_rt_arg(args, count, index));
}

typedef double (*math_variadic_fn)(double *, uint64_t);

static tsv math_variadic(math_variadic_fn evaluate, const tsv *args,
                         uint64_t count) {
  // Coerce every input even when a previous value already fixes the result.
  double small[8];
  double *values = count <= sizeof small / sizeof *small
                       ? small
                       : xrealloc(NULL, count * sizeof(double));
  tsv result = TSV_EXCEPTION;
  uint64_t i = 0;
  for (; i < count; i++) {
    tsv value = math_convert_arg(args, count, i);
    if (value == TSV_EXCEPTION)
      break;
    values[i] = tsllvm_rt_number_unbox(value);
  }
  if (i == count)
    result = tsllvm_rt_number_box(evaluate(values, count));
  if (values != small)
    free(values);
  return result;
}

#define MATH_Unary(entry)                                                      \
  tsv x = math_convert_arg(args, count, 0);                                    \
  return x == TSV_EXCEPTION                                                    \
             ? x                                                               \
             : tsllvm_rt_number_box(entry(tsllvm_rt_number_unbox(x)));

#define MATH_Binary(entry)                                                     \
  tsv x = math_convert_arg(args, count, 0);                                    \
  if (x == TSV_EXCEPTION)                                                      \
    return x;                                                                  \
  tsv y = math_convert_arg(args, count, 1);                                    \
  return y == TSV_EXCEPTION                                                    \
             ? y                                                               \
             : tsllvm_rt_number_box(entry(tsllvm_rt_number_unbox(x),           \
                                          tsllvm_rt_number_unbox(y)));

#define MATH_Variadic(entry) return math_variadic(entry, args, count);

#define MATH_Random(entry) return entry();

#define CONSOLE(name, formatter, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)
#define MATH_METHOD(name, arity, policy, entry, llvm)                          \
  tsv tsllvm_rt_math_##name(const tsv *args, uint64_t count) {                 \
    (void)args;                                                                \
    (void)count;                                                               \
    MATH_##policy(entry)                                                       \
  }
#include "../abi/tsllvm_intrinsics.def"
#undef MATH_Random
#undef MATH_Variadic
#undef MATH_Binary
#undef MATH_Unary
