#ifdef TSLLVM_WITH_TEMPORAL
#include "tsllvm_temporal_duration.c"

static tsv temporal_namespace(void) {
  if (REALM_STATE(temporal_namespace))
    return REALM_STATE(temporal_namespace);
  tsv value = object_new(object_prototype, TSV_HEAP_OBJECT);
  tsobject *object = as_object(value);
  define(object, well_known_toStringTag(), from_str(ascii("Temporal")),
         CONFIGURABLE);
  init_temporal_duration();
  define(object, ascii("Duration"), REALM_STATE(temporal_duration_constructor),
         WRITABLE | CONFIGURABLE);
  REALM_STATE(temporal_namespace) = value;
  return value;
}
#define TEMPORAL_REALM_VALUE                                                   \
  (RT_LINKED(TSLLVM_LINK_TEMPORAL) ? temporal_namespace() : 0)
#else
#define TEMPORAL_REALM_VALUE 0
#endif
