#include <fast_float/fast_float.h>

#include <cstdint>
#include <limits>
#include <system_error>

extern "C" double tsllvm_decimal_from_chars(const uint16_t *first,
                                            const uint16_t *last) {
  // The C runtime stores UTF-16 in uint16_t. Compile this adapter without
  // strict aliasing so fast_float can read those code units as char16_t.
  const auto *begin = reinterpret_cast<const char16_t *>(first);
  const auto *end = reinterpret_cast<const char16_t *>(last);
  constexpr auto format = fast_float::chars_format::general |
                          fast_float::chars_format::allow_leading_plus |
                          fast_float::chars_format::no_infnan;
  double value;
  const auto result = fast_float::from_chars(begin, end, value, format);
  return result.ptr == end && result.ec != std::errc::invalid_argument
             ? value
             : std::numeric_limits<double>::quiet_NaN();
}
