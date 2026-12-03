// Native layout and ownership contract shared with DynToLLVM.
#ifndef TSLLVM_LAYOUT_H
#define TSLLVM_LAYOUT_H

#include "tsllvm_nullability.h"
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
  TSV_HEAP_ASYNC_DISPOSABLE_STACK,
  TSV_HEAP_URL_PARAMS,
  TSV_HEAP_URL_PARAMS_ITERATOR
} tsheapkind;

typedef struct {
  int32_t rc;
  uint32_t shape_id;
  uint32_t kind;
} tsheapheader;

// Native storage for a synchronous IteratorRecord.
#define TSLLVM_ITERATOR_RECORD_WORDS 9

// Native storage for a logical call scope, including its boxed root range.
#define TSLLVM_STACK_FRAME_WORDS 8

typedef struct tsstr tsstr;
typedef struct tsstr_buffer tsstr_buffer;

/// An immutable view of a contiguous UTF-16 prefix.
struct tsstr {
  tsheapheader header;
  uint32_t len;
  uint16_t *TSLLVM_NONNULL units;
  tsstr_buffer *TSLLVM_NULLABLE buffer;
};
typedef struct tsproperty tsproperty;
typedef struct tsprivate tsprivate;
typedef struct tsclass tsclass;
typedef struct tswatchlink tswatchlink;
typedef struct {
  tsv prototype;
  uint64_t *TSLLVM_NULLABLE slots;
  tsproperty *TSLLVM_NULLABLE dictionary;
  uint32_t *TSLLVM_NULLABLE dictionary_indices;
  tswatchlink *TSLLVM_NULLABLE watchpoints;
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
  tsprivate *TSLLVM_NULLABLE private_elements;
  tsv wrapped;
  bool has_wrapped;
} tsobject;

// Literal reads keep one own-property plan and three additional shape chains.
// The cache holds only scalar IDs and slot metadata, so it adds no heap roots.
typedef struct {
  uint64_t plan;
  uint64_t shapes;
} tsliteral_read_entry;

#define TSLLVM_LITERAL_READ_ADDITIONAL 3

typedef struct {
  uint64_t own;
  tsliteral_read_entry additional[TSLLVM_LITERAL_READ_ADDITIONAL];
  uint64_t generic;
} tsliteral_read_cache;

typedef tsv (*tscode)(tsv self, tsv receiver, const tsv *TSLLVM_NULLABLE args,
                      uint64_t count, tsv new_target);

typedef union {
  tsv value;
  tscell *TSLLVM_NULLABLE ref;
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

// The descriptor records how to read edges. Tagged cells and value captures
// own their boxed value.
// Reference captures and mapped properties alias the owning cell. Native reader
// pointers refer to code and add no managed edge.
#define TSLLVM_FIELD_LAYOUT(FIELD)                                             \
  FIELD(FIELD_I32, TSLLVM_EDGE_NONE)                                           \
  FIELD(FIELD_F64, TSLLVM_EDGE_NONE)                                           \
  FIELD(FIELD_ACYCLIC, TSLLVM_EDGE_RAW)                                        \
  FIELD(FIELD_HEAP, TSLLVM_EDGE_RAW)                                           \
  FIELD(FIELD_TAGGED, TSLLVM_EDGE_BOXED)

#define TSLLVM_FIELD_ENUM(field, edge) field,
typedef enum { TSLLVM_FIELD_LAYOUT(TSLLVM_FIELD_ENUM) } tsfield;
#undef TSLLVM_FIELD_ENUM

typedef enum { TSLLVM_EDGE_NONE, TSLLVM_EDGE_RAW, TSLLVM_EDGE_BOXED } tsedge;
enum { TSLLVM_FRAME_EDGE_END = 0xff };

static inline tsedge tsfield_edge(tsfield field) {
  switch (field) {
#define TSLLVM_FIELD_EDGE(field, edge)                                         \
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
tsv tsllvm_rt_object_define(tsv object, tsv key, tsv value, uint64_t mode);
tsv tsllvm_rt_namespace_new(void);
void tsllvm_rt_namespace_export(tsv object, tsv key,
                                tsnamespace_reader TSLLVM_NULLABLE reader,
                                tsv value);
void *TSLLVM_NONNULL tsllvm_rt_cell_alloc(void)
    __attribute__((returns_nonnull));
tscell *TSLLVM_NONNULL tsllvm_rt_cell(tsv initial)
    __attribute__((returns_nonnull));
tsv tsllvm_rt_closure(tscode TSLLVM_NONNULL code, tsv name, tsv source,
                      uint64_t arity, int32_t ordinary, uint64_t count)
    __attribute__((nonnull(1)));
tsv tsllvm_rt_invoke_known(tsv callee, tsv receiver,
                           const tsv *TSLLVM_NULLABLE args, uint64_t count,
                           tscode TSLLVM_NONNULL entry)
    __attribute__((nonnull(5)));
void tsllvm_rt_capture_set_value(tsv fn, uint64_t index, tsv value);
void tsllvm_rt_capture_set_ref(tsv fn, uint64_t index,
                               tscell *TSLLVM_NONNULL ref)
    __attribute__((nonnull(3)));
tsv tsllvm_rt_capture_value(tsv fn, uint64_t index);
tscell *TSLLVM_NULLABLE tsllvm_rt_capture_ref(tsv fn, uint64_t index);

#ifdef __cplusplus
}
#endif

#endif // TSLLVM_LAYOUT_H
