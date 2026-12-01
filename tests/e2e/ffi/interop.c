#include <stdint.h>

typedef struct {
  int32_t x;
  int32_t y;
} Point;

int32_t point_translate(Point *point, int32_t dx, int32_t dy) {
  point->x += dx;
  point->y += dy;
  return point->x + point->y;
}

double invoke_callback(double (*callback)(void *, int32_t, double), void *data,
                       int32_t code, double number) {
  return callback(data, code, number);
}

void invoke_void_callback(void (*callback)(void)) { callback(); }

int8_t invoke_scalar_callback(int8_t (*callback)(int8_t, uint32_t, uint64_t,
                                                 float),
                              int8_t small, uint32_t word, uint64_t wide,
                              float fraction) {
  return callback(small, word, wide, fraction);
}

int8_t narrow8(int8_t value, uint8_t other) { return value + other; }

uint16_t narrow16(int16_t value, uint16_t other) { return value + other; }

char char_identity(char value) { return value; }
