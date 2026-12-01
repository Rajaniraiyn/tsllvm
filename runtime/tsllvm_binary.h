#ifndef TSLLVM_BINARY_H
#define TSLLVM_BINARY_H

typedef enum {
#define TYPED_ARRAY_INTRINSIC(name, kind, shift) kind,
#include "tsllvm_typed_array_intrinsics.def"
#undef TYPED_ARRAY_INTRINSIC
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
  bool non_detachable;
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
static tsv typed_array_get(tsview *view, uint64_t index);
static bool typed_array_write(tsview *view, double index, tsv value);
static bool typed_array_iterator_length(tsv value, uint64_t *length);

#endif
