#ifdef TSLLVM_WITH_TEMPORAL
// clang-format off
#include "tsllvm_temporal_options.c"
#include "tsllvm_temporal_duration.c"
#include "tsllvm_temporal_instant.c"
#include "tsllvm_temporal_plain_time.c"
// clang-format on

static tsv temporal_namespace(void) {
  if (REALM_STATE(temporal_namespace))
    return REALM_STATE(temporal_namespace);
  tsv value = object_new(object_prototype, TSV_HEAP_OBJECT);
  tsobject *object = as_object(value);
  define(object, well_known_toStringTag(), from_str(ascii("Temporal")),
         CONFIGURABLE);
  if (RT_LINKED(TSLLVM_LINK_TEMPORAL_PLAIN_TIME)) {
    init_temporal_plain_time();
    define(object, ascii("PlainTime"),
           REALM_STATE(temporal_plain_time_constructor),
           WRITABLE | CONFIGURABLE);
  }
  init_temporal_duration();
  define(object, ascii("Duration"), REALM_STATE(temporal_duration_constructor),
         WRITABLE | CONFIGURABLE);
  if (RT_LINKED(TSLLVM_LINK_TEMPORAL_INSTANT)) {
    init_temporal_instant();
    define(object, ascii("Instant"), REALM_STATE(temporal_instant_constructor),
           WRITABLE | CONFIGURABLE);
  }
  REALM_STATE(temporal_namespace) = value;
  return value;
}
#define TEMPORAL_REALM_VALUE                                                   \
  (RT_LINKED(TSLLVM_LINK_TEMPORAL) ? temporal_namespace() : 0)
#else
#define TEMPORAL_REALM_VALUE 0
#endif
