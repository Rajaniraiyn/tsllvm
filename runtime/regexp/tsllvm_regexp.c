// Included by tsllvm_rt.c after the shared property and array helpers.
#include "../generated/tsllvm_regexp_case.inc"
#include "tsllvm_regexp_jit.h"

enum {
  RX_GLOBAL = 1,
  RX_IGNORE_CASE = 2,
  RX_MULTILINE = 4,
  RX_DOT_ALL = 8,
  RX_UNICODE = 16,
  RX_STICKY = 32,
  RX_INDICES = 64,
  RX_UNICODE_SETS = 128,
};

enum {
  RX_CODE_POINTS = 1,
  RX_BACKWARD = 2,
  RX_FOLD = 4,
  RX_LINES = 8,
  RX_SEARCH_START_ONLY = 16,
};

// Backtracking keeps a trail of register writes instead of copying the
// register file into every choice. A choice holds its continuation, the
// position and the trail length when it was pushed; popping it undoes the
// later writes in reverse order. Writes with no choice to return to are not
// recorded.
typedef struct {
  const tsstr *input;
  uint64_t *regs;
  uint64_t *choices;
  uint64_t *trail;
  uint8_t *visited;
  uint8_t visited_inline[64];
  uint64_t choices_inline[3 * 16];
  uint64_t trail_inline[2 * 16];
  size_t states, positions;
  size_t width, depth, capacity;
  size_t trail_length, trail_capacity;
  bool search_start_only;
} rx_state;

enum { RX_CHOICE_WORDS = 3, RX_TRAIL_WORDS = 2 };

typedef int32_t (*rx_matcher)(rx_state *);

typedef struct {
  tsobject object;
  rx_matcher matcher;
  tsstr *pattern, *source;
  const char *names;
  size_t registers, captures, states;
  uint8_t flags;
} tsregexp;

static tsregexp *as_regexp(tsv value) { return (tsregexp *)as_object(value); }

uint64_t tsllvm_rt_regexp_get(rx_state *state, uint64_t index,
                              uint64_t unused) {
  (void)unused;
  return state->regs[index];
}

// Doubles a growable buffer that starts in inline storage.
static RT_COLD uint64_t *rx_grow(uint64_t *data, const uint64_t *inline_data,
                                 size_t *capacity, size_t stride) {
  if (*capacity > SIZE_MAX / 4 / sizeof(uint64_t) / stride)
    fatal("RegExp backtracking state is too large");
  size_t used = *capacity * stride * sizeof *data;
  *capacity *= 2;
  size_t bytes = *capacity * stride * sizeof *data;
  if (data != inline_data)
    return xrealloc(data, bytes);
  uint64_t *grown = xrealloc(NULL, bytes);
  memcpy(grown, inline_data, used);
  return grown;
}

static inline void rx_record(rx_state *state, uint64_t index) {
  if (state->trail_length == state->trail_capacity)
    state->trail = rx_grow(state->trail, state->trail_inline,
                           &state->trail_capacity, RX_TRAIL_WORDS);
  uint64_t *entry = state->trail + state->trail_length++ * RX_TRAIL_WORDS;
  entry[0] = index;
  entry[1] = state->regs[index];
}

uint64_t tsllvm_rt_regexp_set(rx_state *state, uint64_t index, uint64_t value) {
  // Every choice restores the position itself.
  if (index && state->depth && state->regs[index] != value)
    rx_record(state, index);
  state->regs[index] = value;
  return 0;
}

uint64_t tsllvm_rt_regexp_clear(rx_state *state, uint64_t first, uint64_t end) {
  if (state->depth)
    for (uint64_t i = first ? first : 1; i < end; i++)
      if (state->regs[i] != UINT64_MAX)
        rx_record(state, i);
  memset(state->regs + first, 0xff, (end - first) * sizeof *state->regs);
  return 0;
}

uint64_t tsllvm_rt_regexp_depth(rx_state *state, uint64_t a, uint64_t b) {
  (void)a;
  (void)b;
  return state->depth;
}

// Discarded choices keep their trail entries: they undo writes made after
// the choices that remain, so popping one of those still restores them.
uint64_t tsllvm_rt_regexp_truncate(rx_state *state, uint64_t depth,
                                   uint64_t unused) {
  (void)unused;
  state->depth = depth;
  if (!depth)
    state->trail_length = 0;
  return 0;
}

uint64_t tsllvm_rt_regexp_push(rx_state *state, uint64_t label,
                               uint64_t unused) {
  (void)unused;
  if (state->depth == state->capacity)
    state->choices = rx_grow(state->choices, state->choices_inline,
                             &state->capacity, RX_CHOICE_WORDS);
  uint64_t *choice = state->choices + state->depth++ * RX_CHOICE_WORDS;
  choice[0] = label;
  choice[1] = state->regs[0];
  choice[2] = state->trail_length;
  return 0;
}

uint64_t tsllvm_rt_regexp_pop(rx_state *state, uint64_t a, uint64_t b) {
  (void)a;
  (void)b;
  if (!state->depth)
    return UINT64_MAX;
  const uint64_t *choice = state->choices + --state->depth * RX_CHOICE_WORDS;
  while (state->trail_length > choice[2]) {
    const uint64_t *entry =
        state->trail + --state->trail_length * RX_TRAIL_WORDS;
    state->regs[entry[0]] = entry[1];
  }
  state->regs[0] = choice[1];
  return choice[0];
}

static inline bool rx_mark_visited(rx_state *state, uint64_t id,
                                   size_t positions) {
  size_t bit = id * positions + state->regs[0];
  uint8_t mask = 1u << (bit % 8);
  uint8_t *cell = &state->visited[bit / 8];
  uint8_t previous = *cell;
  *cell = previous | mask;
  return !(previous & mask);
}

static RT_COLD uint64_t rx_first_visit(rx_state *state, uint64_t id,
                                       size_t positions) {
  if (!positions || state->states > (SIZE_MAX - 7) / positions)
    fatal("RegExp state table is too large");
  size_t bytes = (state->states * positions + 7) / 8;
  state->visited = xcalloc(bytes, 1);
  return rx_mark_visited(state, id, positions);
}

uint64_t tsllvm_rt_regexp_visit(rx_state *state, uint64_t id, uint64_t unused) {
  (void)unused;
  size_t positions = state->positions;
  if (!state->visited)
    return rx_first_visit(state, id, positions);
  return rx_mark_visited(state, id, positions);
}

static bool rx_high(uint32_t unit) { return unit >= 0xd800 && unit <= 0xdbff; }
static bool rx_low(uint32_t unit) { return unit >= 0xdc00 && unit <= 0xdfff; }

// Read in the matcher direction, carrying an absolute UTF-16 offset. Unicode
// modes combine only adjacent lead/trail surrogates and keep lone surrogates.
static uint32_t rx_read(const tsstr *input, uint64_t *position, unsigned mode) {
  uint64_t i = *position;
  if (mode & RX_BACKWARD) {
    if (!i)
      return UINT32_MAX;
    uint32_t cp = input->units[--i];
    if ((mode & RX_CODE_POINTS) && rx_low(cp) && i &&
        rx_high(input->units[i - 1]))
      cp = 0x10000 + (input->units[--i] - 0xd800) * 1024 + cp - 0xdc00;
    *position = i;
    return cp;
  }
  if (i >= input->len)
    return UINT32_MAX;
  uint32_t cp = input->units[i++];
  if ((mode & RX_CODE_POINTS) && rx_high(cp) && i < input->len &&
      rx_low(input->units[i]))
    cp = 0x10000 + (cp - 0xd800) * 1024 + input->units[i++] - 0xdc00;
  *position = i;
  return cp;
}

static uint32_t rx_canonicalize(uint32_t cp, unsigned mode) {
  if (!(mode & RX_FOLD))
    return cp;
  const uint32_t (*pairs)[2] = rx_case_legacy;
  size_t lo = 0, hi = sizeof rx_case_legacy / sizeof *rx_case_legacy;
  if (mode & RX_CODE_POINTS) {
    pairs = rx_case_unicode;
    hi = sizeof rx_case_unicode / sizeof *rx_case_unicode;
  }
  while (lo < hi) {
    size_t middle = lo + (hi - lo) / 2;
    if (pairs[middle][0] == cp)
      return pairs[middle][1];
    if (pairs[middle][0] < cp)
      lo = middle + 1;
    else
      hi = middle;
  }
  return cp;
}

uint64_t tsllvm_rt_regexp_read(rx_state *state, uint64_t mode,
                               uint64_t unused) {
  (void)unused;
  return rx_canonicalize(rx_read(state->input, &state->regs[0], mode), mode);
}

static uint32_t rx_read_u32(const uint8_t *data) {
  return data[0] | ((uint32_t)data[1] << 8) | ((uint32_t)data[2] << 16) |
         ((uint32_t)data[3] << 24);
}

static __attribute__((noinline)) uint64_t rx_character_class(
    rx_state *state, const uint8_t *ranges, uint64_t count, uint64_t mode) {
  uint64_t index = state->regs[0];
  uint32_t cp = rx_canonicalize(rx_read(state->input, &index, mode), mode);
  uint64_t lo = 0, hi = count;
  while (lo < hi) {
    uint64_t middle = lo + (hi - lo) / 2;
    const uint8_t *bounds = ranges + 8 * middle;
    if (cp < rx_read_u32(bounds)) {
      hi = middle;
    } else if (cp > rx_read_u32(bounds + 4)) {
      lo = middle + 1;
    } else {
      state->regs[0] = index;
      return 1;
    }
  }
  return 0;
}

// Single intervals in forward UTF-16 mode can use a bounded unit load.
uint64_t tsllvm_rt_regexp_character(rx_state *state, const uint8_t *ranges,
                                    uint64_t count, uint64_t mode) {
  if (count != 1 || mode != 0)
    return rx_character_class(state, ranges, count, mode);
  uint64_t index = state->regs[0];
  if (index >= state->input->len)
    return 0;
  uint32_t unit = state->input->units[index];
  if (unit < rx_read_u32(ranges) || unit > rx_read_u32(ranges + 4))
    return 0;
  state->regs[0] = index + 1;
  return 1;
}

static bool rx_line(uint32_t cp) {
  return cp == '\n' || cp == '\r' || cp == 0x2028 || cp == 0x2029;
}

static bool rx_word(uint32_t cp, unsigned mode) {
  cp = rx_canonicalize(cp, mode);
  return (cp >= 'a' && cp <= 'z') || (cp >= 'A' && cp <= 'Z') ||
         (cp >= '0' && cp <= '9') || cp == '_';
}

uint64_t tsllvm_rt_regexp_assert(rx_state *state, uint64_t kind,
                                 uint64_t mode) {
  uint64_t pos = state->regs[0];
  if (kind == 0) {
    if (mode & RX_SEARCH_START_ONLY)
      state->search_start_only = true;
    return !pos || ((mode & RX_LINES) && rx_line(state->input->units[pos - 1]));
  }
  if (kind == 1)
    return pos == state->input->len ||
           ((mode & RX_LINES) && rx_line(state->input->units[pos]));
  uint64_t left = pos, right = pos;
  unsigned forward = (unsigned)mode & ~RX_BACKWARD;
  bool before =
      rx_word(rx_read(state->input, &left, forward | RX_BACKWARD), forward);
  bool after = rx_word(rx_read(state->input, &right, forward), forward);
  return (before != after) == (kind == 2);
}

uint64_t tsllvm_rt_regexp_reference(rx_state *state, uint64_t capture,
                                    uint64_t mode) {
  uint64_t first = state->regs[capture * 2];
  uint64_t last = state->regs[capture * 2 + 1];
  if (first == UINT64_MAX || last == UINT64_MAX)
    return 1;
  uint64_t position = state->regs[0];
  bool backward = mode & RX_BACKWARD;
  uint64_t cursor = backward ? last : first;
  uint64_t stop = backward ? first : last;
  while (cursor != stop) {
    uint32_t expected = rx_read(state->input, &cursor, mode);
    uint32_t actual = rx_read(state->input, &position, mode);
    if (rx_canonicalize(expected, mode) != rx_canonicalize(actual, mode))
      return 0;
  }
  state->regs[0] = position;
  return 1;
}

static bool inherits_regexp_prototype(tsv value) {
  for (tsv ancestor = as_object(value)->properties.prototype;
       is_object(ancestor);
       ancestor = as_object(ancestor)->properties.prototype) {
    if (ancestor == builtin_RegExpPrototype)
      return true;
  }
  return false;
}

STATIC_STR(rx_last_index, "lastIndex")
STATIC_STR(rx_source_key, "source")
STATIC_STR(rx_flags_key, "flags")
STATIC_STR(rx_exec_key, "exec")
STATIC_STR(rx_groups_key, "groups")
STATIC_STR(rx_index_key, "index")
STATIC_STR(rx_input_key, "input")
STATIC_STR(rx_indices_key, "indices")

static const struct {
  const char *name;
  char letter;
  uint8_t bit;
} regexp_flags[] = {
    {"hasIndices", 'd', RX_INDICES},       {"global", 'g', RX_GLOBAL},
    {"ignoreCase", 'i', RX_IGNORE_CASE},   {"multiline", 'm', RX_MULTILINE},
    {"dotAll", 's', RX_DOT_ALL},           {"unicode", 'u', RX_UNICODE},
    {"unicodeSets", 'v', RX_UNICODE_SETS}, {"sticky", 'y', RX_STICKY},
};

static tsstr *rx_flags_string(uint8_t bits) {
  char flags[sizeof regexp_flags / sizeof *regexp_flags];
  unsigned n = 0;
  for (size_t i = 0; i < sizeof regexp_flags / sizeof *regexp_flags; i++)
    if (bits & regexp_flags[i].bit)
      flags[n++] = regexp_flags[i].letter;
  return str_from_ascii(flags, n);
}

static tsstr *rx_escape_source(tsstr *pattern) {
  if (!pattern->len)
    return ascii("(?:)");
  tsstr *source = str_alloc(pattern->len * 6);
  unsigned class_depth = 0;
  bool escaped = false;
  uint32_t n = 0;
  for (uint32_t i = 0; i < pattern->len; i++) {
    uint16_t unit = pattern->units[i];
    if (rx_line(unit)) {
      if (escaped)
        n--;
      const char *escape = unit == '\n'     ? "\\n"
                           : unit == '\r'   ? "\\r"
                           : unit == 0x2028 ? "\\u2028"
                                            : "\\u2029";
      for (; *escape; escape++)
        source->units[n++] = (uint8_t)*escape;
    } else {
      if (!escaped && unit == '/' && !class_depth)
        source->units[n++] = '\\';
      source->units[n++] = unit;
      if (!escaped && unit == '[')
        class_depth = 1;
      if (!escaped && unit == ']')
        class_depth = 0;
    }
    escaped = !escaped && unit == '\\';
  }
  source->len = n;
  return source;
}

static tsv rx_get_source(tsv self, tsv receiver, const tsv *args, uint64_t n,
                         tsv new_target) {
  (void)self;
  (void)args;
  (void)n;
  (void)new_target;
  if (is_regexp(receiver))
    return from_str(as_regexp(receiver)->source);
  if (receiver == builtin_RegExpPrototype)
    return from_str(ascii("(?:)"));
  type_error("RegExp.prototype.source getter called on non-RegExp object");
  return TSV_EXCEPTION;
}

static tsv rx_get_flag(tsv receiver, size_t index) {
  if (is_regexp(receiver))
    return from_bool(as_regexp(receiver)->flags & regexp_flags[index].bit);
  if (receiver == builtin_RegExpPrototype)
    return TSV_UNDEFINED;
  return PROPERTY_ERROR(ascii("RegExp.prototype."),
                        ascii(regexp_flags[index].name),
                        ascii(" getter called on non-RegExp object"));
}

#define RX_FLAG_GETTER(name, index)                                            \
  static tsv rx_##name(tsv self, tsv receiver, const tsv *args, uint64_t n,    \
                       tsv new_target) {                                       \
    (void)self;                                                                \
    (void)args;                                                                \
    (void)n;                                                                   \
    (void)new_target;                                                          \
    return rx_get_flag(receiver, index);                                       \
  }
RX_FLAG_GETTER(hasIndices, 0)
RX_FLAG_GETTER(global, 1)
RX_FLAG_GETTER(ignoreCase, 2)
RX_FLAG_GETTER(multiline, 3)
RX_FLAG_GETTER(dotAll, 4)
RX_FLAG_GETTER(unicode, 5)
RX_FLAG_GETTER(unicodeSets, 6)
RX_FLAG_GETTER(sticky, 7)
#undef RX_FLAG_GETTER

static tsv rx_get_flags(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        tsv new_target) {
  (void)self;
  (void)args;
  (void)n;
  (void)new_target;
  if (!is_object(receiver))
    return PROPERTY_ERROR(
        ascii("RegExp.prototype.flags getter called on non-object "),
        diagnostic_value(receiver));
  uint8_t bits = 0;
  for (size_t i = 0; i < sizeof regexp_flags / sizeof *regexp_flags; i++) {
    tsv value = get_property(receiver, ascii(regexp_flags[i].name));
    if (value == TSV_EXCEPTION)
      return value;
    if (truthy(value))
      bits |= regexp_flags[i].bit;
  }
  return from_str(rx_flags_string(bits));
}

static tsstr *rx_display(tsstr *source, tsstr *flags) {
  tsstr *prefix = str_concat(ascii("/"), source);
  tsstr *head = prefix ? str_concat(prefix, ascii("/")) : NULL;
  return head ? str_concat(head, flags) : NULL;
}

static tsv rx_to_string(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        tsv new_target) {
  (void)self;
  (void)args;
  (void)n;
  (void)new_target;
  if (!is_object(receiver))
    return PROPERTY_ERROR(ascii("Method RegExp.prototype.toString called on "
                                "incompatible receiver "),
                          diagnostic_value(receiver));
  tsv value = get_property(receiver, rx_source_key());
  tsstr *source = value == TSV_EXCEPTION ? NULL : to_string(value);
  if (!source)
    return TSV_EXCEPTION;
  value = get_property(receiver, rx_flags_key());
  tsstr *flags = value == TSV_EXCEPTION ? NULL : to_string(value);
  tsstr *result = flags ? rx_display(source, flags) : NULL;
  return result ? from_str(result) : TSV_EXCEPTION;
}

static tsv rx_make_indices(uint64_t start, uint64_t end) {
  tsv array = tsllvm_rt_array_new();
  tsllvm_rt_array_append(array, from_d((double)start));
  tsllvm_rt_array_append(array, from_d((double)end));
  return array;
}

static void rx_define_named(tsv groups, tsstr *name, tsv value) {
  tsobject *object = as_object(groups);
  if (value != TSV_UNDEFINED || own_index(object, name) == UINT32_MAX)
    define(object, name, value, DATA_PROPERTY);
}

static tsv rx_result(const tsregexp *regexp, const rx_state *state,
                     uint64_t start) {
  bool with_indices = regexp->flags & RX_INDICES;
  tsv result = tsllvm_rt_array_new();
  tsv indices = with_indices ? tsllvm_rt_array_new() : TSV_UNDEFINED;
  tsv groups = TSV_UNDEFINED, indices_groups = TSV_UNDEFINED;
  const char *name = regexp->names;
  for (size_t i = 0; i <= regexp->captures; i++) {
    uint64_t first = i ? state->regs[i * 2] : start;
    uint64_t last = i ? state->regs[i * 2 + 1] : state->regs[0];
    bool present = first != UINT64_MAX;
    tsv text = present ? from_str(string_slice(state->input, first, last))
                       : TSV_UNDEFINED;
    tsllvm_rt_array_append(result, text);
    tsv match_indices = TSV_UNDEFINED;
    if (with_indices) {
      if (present)
        match_indices = rx_make_indices(first, last);
      tsllvm_rt_array_append(indices, match_indices);
    }
    if (i) {
      size_t len = strlen(name);
      if (len) {
        tsstr *key = str_from_wtf8((const uint8_t *)name, len);
        if (groups == TSV_UNDEFINED) {
          groups = object_new(TSV_NULL, TSV_HEAP_OBJECT);
          if (with_indices)
            indices_groups = object_new(TSV_NULL, TSV_HEAP_OBJECT);
        }
        rx_define_named(groups, key, text);
        if (with_indices)
          rx_define_named(indices_groups, key, match_indices);
      }
      name += len + 1;
    }
  }
  tsobject *array = as_object(result);
  define(array, rx_index_key(), from_d((double)start), DATA_PROPERTY);
  define(array, rx_input_key(), from_str((tsstr *)state->input), DATA_PROPERTY);
  define(array, rx_groups_key(), groups, DATA_PROPERTY);
  if (with_indices) {
    define(as_object(indices), rx_groups_key(), indices_groups, DATA_PROPERTY);
    define(array, rx_indices_key(), indices, DATA_PROPERTY);
  }
  return result;
}

typedef enum {
  RX_EXEC_BOOLEAN,
  RX_EXEC_INDEX,
  RX_EXEC_TEXT,
  RX_EXEC_ARRAY
} rx_exec_result;

static tsv rx_builtin_exec(tsv receiver, const tsstr *input,
                           rx_exec_result mode) {
  tsregexp *regexp = as_regexp(receiver);
  tsv index = get_property(receiver, rx_last_index());
  if (index == TSV_EXCEPTION)
    return index;
  tsv number = tsllvm_rt_unary_plus(index);
  if (number == TSV_EXCEPTION)
    return number;
  double numeric = to_d(number);
  uint64_t start = 0;
  bool stateful = regexp->flags & (RX_GLOBAL | RX_STICKY);
  if (stateful && numeric >= 1)
    start = numeric >= input->len + 1.0 ? (uint64_t)input->len + 1
                                        : (uint64_t)numeric;
  bool unicode = regexp->flags & (RX_UNICODE | RX_UNICODE_SETS);
  if (unicode && start > 0 && start < input->len &&
      rx_low(input->units[start]) && rx_high(input->units[start - 1]))
    start--;

  uint64_t inline_registers[16];
  rx_state state = {.input = input,
                    .width = regexp->registers,
                    .states = regexp->states,
                    .positions = (size_t)input->len + 1};
  state.regs = state.width <= 16
                   ? inline_registers
                   : xrealloc(NULL, state.width * sizeof *state.regs);
  state.capacity = sizeof state.choices_inline / sizeof *state.choices_inline /
                   RX_CHOICE_WORDS;
  state.trail_capacity =
      sizeof state.trail_inline / sizeof *state.trail_inline / RX_TRAIL_WORDS;
  state.trail = state.trail_inline;
  if (state.states && state.positions &&
      state.states <= sizeof state.visited_inline * 8 / state.positions)
    state.visited = state.visited_inline;
  state.choices = state.choices_inline;
  tsv result = TSV_NULL;
  for (; start <= input->len;) {
    memset(state.regs, 0xff, state.width * sizeof *state.regs);
    state.regs[0] = start;
    state.depth = 0;
    state.trail_length = 0;
    if (regexp->matcher(&state)) {
      if (stateful && tsllvm_rt_object_set(receiver, from_str(rx_last_index()),
                                           from_d((double)state.regs[0]),
                                           1) == TSV_EXCEPTION)
        result = TSV_EXCEPTION;
      else {
        switch (mode) {
        case RX_EXEC_BOOLEAN:
          result = TSV_TRUE;
          break;
        case RX_EXEC_INDEX:
          result = from_d(start);
          break;
        case RX_EXEC_TEXT:
          result = from_str(string_slice(input, start, state.regs[0]));
          break;
        case RX_EXEC_ARRAY:
          result = rx_result(regexp, &state, start);
          break;
        }
      }
      break;
    }
    if (state.search_start_only || (regexp->flags & RX_STICKY) ||
        start == input->len)
      break;
    rx_read(input, &start, unicode ? RX_CODE_POINTS : 0);
  }
  if (result == TSV_NULL && stateful &&
      tsllvm_rt_object_set(receiver, from_str(rx_last_index()), from_d(0), 1) ==
          TSV_EXCEPTION)
    result = TSV_EXCEPTION;
  if (state.regs != inline_registers)
    free(state.regs);
  if (state.choices != state.choices_inline)
    free(state.choices);
  if (state.trail != state.trail_inline)
    free(state.trail);
  if (state.visited != state.visited_inline)
    free(state.visited);
  return result;
}

static tsv rx_exec(tsv self, tsv receiver, const tsv *args, uint64_t n,
                   tsv new_target) {
  (void)self;
  (void)new_target;
  if (!is_regexp(receiver))
    return PROPERTY_ERROR(
        ascii("Method RegExp.prototype.exec called on incompatible receiver "),
        diagnostic_value(receiver));
  tsstr *input = to_string(tsllvm_rt_arg(args, n, 0));
  return input ? rx_builtin_exec(receiver, input, RX_EXEC_ARRAY)
               : TSV_EXCEPTION;
}

static tsv rx_regexp_exec(tsv receiver, tsstr *input, rx_exec_result mode) {
  tsv method = get_property(receiver, rx_exec_key());
  if (method == TSV_EXCEPTION)
    return method;
  if (is_regexp(receiver) &&
      (!is_function(method) || as_function(method)->code == rx_exec))
    return rx_builtin_exec(receiver, input, mode);
  if (!is_function(method)) {
    return PROPERTY_ERROR(
        ascii("Method RegExp.prototype.exec called on incompatible receiver "),
        diagnostic_value(receiver));
  }
  tsv argument = from_str(input);
  tsv result = enter_callable(method, receiver, &argument, 1, TSV_UNDEFINED);
  if (result != TSV_EXCEPTION && result != TSV_NULL && !is_object(result))
    return PROPERTY_ERROR(ascii(
        "RegExp exec method returned something other than an Object or null"));
  return result;
}

static tsv rx_test(tsv self, tsv receiver, const tsv *args, uint64_t n,
                   tsv new_target) {
  (void)self;
  (void)new_target;
  if (!is_object(receiver))
    return PROPERTY_ERROR(
        ascii("Method RegExp.prototype.test called on incompatible receiver "),
        diagnostic_value(receiver));
  tsstr *input = to_string(tsllvm_rt_arg(args, n, 0));
  if (!input)
    return TSV_EXCEPTION;
  tsv result = rx_regexp_exec(receiver, input, RX_EXEC_BOOLEAN);
  return result == TSV_EXCEPTION ? result : from_bool(result != TSV_NULL);
}

static tsv rx_new(rx_matcher matcher, tsstr *pattern, uint8_t flags,
                  size_t registers, size_t captures, size_t states,
                  const char *names, tsv prototype) {
  tsstr *source = rx_escape_source(pattern);
  tsregexp *regexp = heap_alloc_layout(sizeof *regexp, HEAP_REGEXP);
  *regexp = (tsregexp){
      .object = {.header = {0, 0, TSV_HEAP_REGEXP},
                 .properties = {.prototype = prototype}},
      .matcher = matcher,
      .pattern = pattern,
      .source = source,
      .names = names,
      .registers = registers,
      .captures = captures,
      .states = states,
      .flags = flags,
  };
  define(&regexp->object, rx_last_index(), from_d(0), WRITABLE);
  tsv value = (uintptr_t)regexp;
#if !TSV_USE_JSC
  value |= TSV_NANBOX_OBJECT;
#endif
  return value;
}

tsv tsllvm_rt_regexp_new(rx_matcher matcher, const uint8_t *source,
                         uint64_t length, uint64_t flags, uint64_t registers,
                         uint64_t captures, uint64_t states,
                         const char *names) {
  init_intrinsics();
  return rx_new(matcher, str_from_wtf8(source, length), (uint8_t)flags,
                registers, captures, states, names, builtin_RegExpPrototype);
}
