#ifndef TSLLVM_BINARY_H
#define TSLLVM_BINARY_H

typedef enum {
  BIN_INT8,
  BIN_UINT8,
  BIN_UINT8_CLAMPED,
  BIN_INT16,
  BIN_UINT16,
  BIN_INT32,
  BIN_UINT32,
  BIN_FLOAT16,
  BIN_FLOAT32,
  BIN_FLOAT64,
  BIN_BIGINT64,
  BIN_BIGUINT64,
  BIN_TYPE_COUNT
} tselement_type;

typedef struct {
  tsobject object;
  uint8_t *bytes;
  uint64_t length;
  uint64_t maximum;
  bool shared;
  bool variable;
  bool detached;
  bool external;
} tsbuffer;

typedef struct {
  tsobject object;
  tsv buffer;
  uint64_t offset;
  uint64_t length; // Bytes, or UINT64_MAX for a length-tracking view.
  tselement_type type;
} tsview;

RT_INLINE bool is_typed_array(tsobject *object) {
  return RT_LINKED(TSLLVM_LINK_BINARY) &&
         object->header.kind == TSV_HEAP_TYPED_ARRAY;
}

static const char *typed_array_name(tsview *view);
static bool binary_numeric_key(tsstr *key, double *index);
RT_INLINE bool binary_valid_index(tsview *view, double index);
RT_INLINE uint64_t typed_array_length(tsview *view);
RT_INLINE tsv typed_array_read(tsview *view, uint64_t index);
static bool typed_array_write(tsview *view, double index, tsv value);
static bool typed_array_iterator_length(tsv value, uint64_t *length);

#endif
