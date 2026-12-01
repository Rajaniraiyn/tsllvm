// Native layout and ownership contract shared with DynToLLVM.
#ifndef TSLLVM_LAYOUT_H
#define TSLLVM_LAYOUT_H

#include "tsllvm_value.h"
#include <stdbool.h>
#include <stddef.h>

// V8's observable maximum string length in UTF-16 code units on 64-bit targets.
#define TSLLVM_MAX_STRING_LENGTH ((1u << 29) - 24)

typedef uint64_t tsv;
typedef tsv tscell;

#define TSLLVM_GLOBAL_SLOT_PREFIX "tsjs.g."
#define TSLLVM_BOXED_CACHE_PREFIX "tsjs.literal.boxed."
#define TSLLVM_RAW_CACHE_PREFIX "tsjs.literal.raw."

// Common header of the little-endian, read-only logical PC records.
enum {
  TSLLVM_STACK_NAME_LENGTH = 0,
  TSLLVM_STACK_LINE = 4,
  TSLLVM_STACK_COLUMN = 8,
  TSLLVM_STACK_FLAGS = 12,
  TSLLVM_STACK_TEXT = 16,
  TSLLVM_STACK_ASYNC = 1,
  TSLLVM_STACK_CONSTRUCTOR = 2,
};

typedef enum {
  TSV_HEAP_STRING,
  TSV_HEAP_FUNCTION,
  TSV_HEAP_ERROR,
  TSV_HEAP_OBJECT,
  TSV_HEAP_ARRAY,
  TSV_HEAP_SYMBOL,
  TSV_HEAP_REGEXP,
  TSV_HEAP_REGEXP_ITERATOR,
  TSV_HEAP_NATIVE_ITERATOR,
  TSV_HEAP_GENERATOR,
  TSV_HEAP_BIGINT,
  TSV_HEAP_COLLECTION,
  TSV_HEAP_COLLECTION_ITERATOR,
  TSV_HEAP_BUFFER,
  TSV_HEAP_DATA_VIEW,
  TSV_HEAP_TYPED_ARRAY,
  TSV_HEAP_PROMISE,
  TSV_HEAP_TIMER,
  TSV_HEAP_DATE,
  TSV_HEAP_ASYNC_GENERATOR,
  TSV_HEAP_WRAPPED_ITERATOR,
  TSV_HEAP_ITERATOR_HELPER,
  TSV_HEAP_PROXY,
  TSV_HEAP_CALLABLE_PROXY,
  TSV_HEAP_FFI_LIBRARY,
  TSV_HEAP_DISPOSABLE_STACK,
  TSV_HEAP_ASYNC_DISPOSABLE_STACK
} tsheapkind;

typedef struct {
  int32_t rc;
  uint32_t shape_id;
  uint32_t kind;
} tsheapheader;

// Native storage for a synchronous IteratorRecord.
#define TSLLVM_ITERATOR_RECORD_WORDS 9

typedef struct tsstr tsstr;
typedef struct tsstr_buffer tsstr_buffer;

/// An immutable view of a contiguous UTF-16 prefix.
struct tsstr {
  tsheapheader header;
  uint32_t len;
  uint16_t *units;
  tsstr_buffer *buffer;
};
typedef struct tsproperty tsproperty;
typedef struct tsprivate tsprivate;
typedef struct tsclass tsclass;
typedef struct tswatchlink tswatchlink;
typedef struct {
  tsv prototype;
  uint64_t *slots;
  tsproperty *dictionary;
  uint32_t *dictionary_indices;
  tswatchlink *watchpoints;
  uint64_t inline_slots[4];
  uint32_t count;
  uint32_t capacity;
  bool module_namespace;
  bool arguments;
  bool nonextensible;
  bool raw_json;
  bool immutable_prototype;
} tsproperties;

typedef struct {
  tsheapheader header;
  tsproperties properties;
  tsprivate *private_elements;
  tsv wrapped;
  bool has_wrapped;
} tsobject;

typedef tsv (*tscode)(tsv self, tsv receiver, const tsv *args, uint64_t count,
                      tsv new_target);

typedef union {
  tsv value;
  tscell *ref;
} tscapture;

// Namespace exports live in the ordinary slot array. A static export is a
// data value. A live export holds a native reader of module-owned storage.
typedef tsv (*tsnamespace_reader)(void);

#ifdef __cplusplus
#define TSLLVM_LAYOUT_ASSERT static_assert
#else
#define TSLLVM_LAYOUT_ASSERT _Static_assert
#endif

TSLLVM_LAYOUT_ASSERT(offsetof(tsobject, header) == 0,
                     "object must start with the shared heap header");
TSLLVM_LAYOUT_ASSERT(sizeof(tscapture) == sizeof(tscell),
                     "either capture kind must fit in one cell-sized slot");
TSLLVM_LAYOUT_ASSERT(sizeof(tsnamespace_reader) == sizeof(uint64_t),
                     "a native export reader must fit in one property slot");

#undef TSLLVM_LAYOUT_ASSERT

enum {
  ENUMERABLE = 1,
  WRITABLE = 2,
  CONFIGURABLE = 4,
  ACCESSOR = 8,
  MAPPED = 16,
  NATIVE_PROPERTY = 32,
  NAMESPACE_EXPORT = 64,
  DATA_PROPERTY = ENUMERABLE | WRITABLE | CONFIGURABLE,
};

#define RAW_PROPERTY (ACCESSOR | MAPPED | NATIVE_PROPERTY | NAMESPACE_EXPORT)

// The descriptor records whether a slot may own a cyclic edge and how to
// read its edges. Tagged cells and value captures own their boxed value.
// Reference captures and mapped properties alias the owning cell. Native reader
// pointers refer to code and add no managed edge.
#define TSLLVM_FIELD_LAYOUT(FIELD)                                             \
  FIELD(FIELD_I32, false, TSLLVM_EDGE_NONE)                                    \
  FIELD(FIELD_F64, false, TSLLVM_EDGE_NONE)                                    \
  FIELD(FIELD_ACYCLIC, false, TSLLVM_EDGE_RAW)                                 \
  FIELD(FIELD_HEAP, true, TSLLVM_EDGE_RAW)                                     \
  FIELD(FIELD_TAGGED, true, TSLLVM_EDGE_BOXED)

#define TSLLVM_FIELD_ENUM(field, cyclic, edge) field,
typedef enum { TSLLVM_FIELD_LAYOUT(TSLLVM_FIELD_ENUM) } tsfield;
#undef TSLLVM_FIELD_ENUM

typedef enum { TSLLVM_EDGE_NONE, TSLLVM_EDGE_RAW, TSLLVM_EDGE_BOXED } tsedge;
enum { TSLLVM_FRAME_EDGE_END = 0xff };

static inline bool tsfield_may_be_cyclic(tsfield field) {
  switch (field) {
#define TSLLVM_FIELD_CYCLIC(field, cyclic, edge)                               \
  case field:                                                                  \
    return cyclic;
    TSLLVM_FIELD_LAYOUT(TSLLVM_FIELD_CYCLIC)
#undef TSLLVM_FIELD_CYCLIC
  }
  return true;
}

static inline tsedge tsfield_edge(tsfield field) {
  switch (field) {
#define TSLLVM_FIELD_EDGE(field, cyclic, edge)                                 \
  case field:                                                                  \
    return edge;
    TSLLVM_FIELD_LAYOUT(TSLLVM_FIELD_EDGE)
#undef TSLLVM_FIELD_EDGE
  }
  return TSLLVM_EDGE_BOXED;
}
#undef TSLLVM_FIELD_LAYOUT

#ifdef __cplusplus
extern "C" {
#endif

tsv tsllvm_rt_object_new(void);
tsv tsllvm_rt_stable_own_data(tsv receiver, tsv key);
tsv tsllvm_rt_stable_own_data_hinted(tsv receiver, tsv key, uint64_t slot);
tsv tsllvm_rt_object_define(tsv object, tsv key, tsv value, uint64_t mode);
tsv tsllvm_rt_namespace_new(void);
void tsllvm_rt_namespace_export(tsv object, tsv key, tsnamespace_reader reader,
                                tsv value);
void *tsllvm_rt_cell_alloc(void);
tscell *tsllvm_rt_cell(tsv initial);
tsv tsllvm_rt_closure(tscode code, tsv name, tsv source, uint64_t arity,
                      int32_t ordinary, uint64_t count);
void tsllvm_rt_capture_set_value(tsv fn, uint64_t index, tsv value);
void tsllvm_rt_capture_set_ref(tsv fn, uint64_t index, tscell *ref);
tsv tsllvm_rt_capture_value(tsv fn, uint64_t index);
tscell *tsllvm_rt_capture_ref(tsv fn, uint64_t index);

#ifdef __cplusplus
}
#endif

#endif // TSLLVM_LAYOUT_H
