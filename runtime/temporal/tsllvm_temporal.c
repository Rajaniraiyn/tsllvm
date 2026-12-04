#ifdef TSLLVM_WITH_TEMPORAL
static bool require_partial_temporal_object(tsv value);
// clang-format off
#include "tsllvm_temporal_options.c"
#include "tsllvm_temporal_duration.c"
#include "tsllvm_temporal_instant.c"
#include "tsllvm_temporal_plain_time.c"
#include "tsllvm_temporal_plain_date.c"
// clang-format on

static bool require_partial_temporal_object(tsv value) {
  if (!is_object(value) || temporal_plain_time(value) ||
      temporal_plain_date(value)) {
    type_error("Expected a partial Temporal property bag");
    return false;
  }
  tsv calendar = get_property(value, ascii("calendar"));
  if (calendar == TSV_EXCEPTION)
    return false;
  if (calendar == TSV_UNDEFINED) {
    tsv zone = get_property(value, ascii("timeZone"));
    if (zone == TSV_EXCEPTION)
      return false;
    if (zone == TSV_UNDEFINED)
      return true;
  }
  type_error("Expected a partial Temporal property bag");
  return false;
}

static tsv temporal_namespace(void) {
  if (REALM_STATE(temporal_namespace))
    return REALM_STATE(temporal_namespace);
  tsv value = object_new(object_prototype, TSV_HEAP_OBJECT);
  tsobject *object = as_object(value);
  define(object, well_known_toStringTag(), from_str(ascii("Temporal")),
         CONFIGURABLE);
  if (RT_LINKED(TSLLVM_LINK_TEMPORAL_PLAIN_DATE)) {
    init_temporal_plain_date();
    define(object, ascii("PlainDate"),
           REALM_STATE(temporal_plain_date_constructor),
           WRITABLE | CONFIGURABLE);
  }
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
