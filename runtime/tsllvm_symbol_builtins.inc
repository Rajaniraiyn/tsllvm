// Included by tsllvm_core_builtins.inc.

enum { SYMBOL_HAS_DESCRIPTION = 1, SYMBOL_REGISTERED = 2 };

static bool symbol_is_registered(const tsstr *symbol) {
  return symbol->header.shape_id & SYMBOL_REGISTERED;
}

static tsstr *new_symbol(tsstr *description) {
  uint32_t length = description ? description->len : 0;
  tsstr *key = str_alloc(length);
  key->header.kind = TSV_HEAP_SYMBOL;
  // This header bit distinguishes undefined from an empty description.
  key->header.shape_id = description ? SYMBOL_HAS_DESCRIPTION : 0;
  if (description)
    memcpy(key->units, description->units, length * sizeof(uint16_t));
  return key;
}

STATIC_STR(symbol_prefix, "Symbol(")
STATIC_STR(symbol_suffix, ")")

static tsstr *symbol_description_string(tsstr *symbol) {
  tsstr *start = str_concat(symbol_prefix(), symbol);
  return start ? str_concat(start, symbol_suffix()) : NULL;
}

#define WELL_KNOWN(name)                                                       \
  static tsstr *well_known_##name(void) {                                      \
    static tsstr *symbol;                                                      \
    if (!symbol)                                                               \
      symbol = new_symbol(ascii("Symbol." #name));                             \
    return symbol;                                                             \
  }
#define CONSOLE(js_name, method, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#include "tsllvm_intrinsics.def"
#undef WELL_KNOWN
#undef CONSOLE
#undef CONSTRUCTOR
#undef METHOD
#undef ALIAS

static tsv symbol_call(tsv self, tsv receiver, const tsv *args, uint64_t n,
                       NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv argument = tsllvm_rt_arg(args, n, 0);
  if (argument == TSV_UNDEFINED)
    return from_key(new_symbol(NULL));
  tsstr *description = to_string(argument);
  return description ? from_key(new_symbol(description)) : TSV_EXCEPTION;
}

typedef struct symbol_registry_entry {
  struct symbol_registry_entry *next;
  tsstr *name;
  tsv symbol;
} symbol_registry_entry;

static symbol_registry_entry *symbol_registry;

static tsv symbol_for(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsstr *name = to_string(tsllvm_rt_arg(args, n, 0));
  if (!name)
    return TSV_EXCEPTION;
  for (symbol_registry_entry *entry = symbol_registry; entry;
       entry = entry->next)
    if (str_eq(name, entry->name))
      return entry->symbol;
  tsstr *key = new_symbol(name);
  key->header.shape_id |= SYMBOL_REGISTERED;
  tsv symbol = from_key(key);
  symbol_registry_entry *entry = heap_alloc(sizeof *entry);
  *entry = (symbol_registry_entry){symbol_registry, name, symbol};
  symbol_registry = entry;
  return symbol;
}

static tsv symbol_key_for(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv symbol = tsllvm_rt_arg(args, n, 0);
  if (!is_symbol(symbol))
    return PROPERTY_ERROR(diagnostic_value(symbol), ascii(" is not a symbol"));
  for (symbol_registry_entry *entry = symbol_registry; entry;
       entry = entry->next)
    if (symbol == entry->symbol)
      return from_str(entry->name);
  return TSV_UNDEFINED;
}

static tsv symbol_value(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        NATIVE_NEW_TARGET) {
  (void)args;
  (void)n;
  tsv value = unbox(receiver);
  return is_symbol(value) ? value : builtin_receiver_error(self, "Symbol");
}

static tsv symbol_to_string(tsv self, tsv receiver, const tsv *args, uint64_t n,
                            NATIVE_NEW_TARGET) {
  tsv value = symbol_value(self, receiver, args, n, TSV_UNDEFINED);
  if (value == TSV_EXCEPTION)
    return value;
  tsstr *string = symbol_description_string(as_str(value));
  return string ? from_str(string) : TSV_EXCEPTION;
}

static tsv symbol_description(tsv self, tsv receiver, const tsv *args,
                              uint64_t n, NATIVE_NEW_TARGET) {
  tsv value = symbol_value(self, receiver, args, n, TSV_UNDEFINED);
  if (value == TSV_EXCEPTION)
    return value;
  tsstr *key = as_str(value);
  if (!(key->header.shape_id & SYMBOL_HAS_DESCRIPTION))
    return TSV_UNDEFINED;
  tsstr *description = str_alloc(key->len);
  memcpy(description->units, key->units, key->len * sizeof(uint16_t));
  return from_str(description);
}

static void define_symbol_properties(tsv constructor, tsv prototype) {
#define CONSOLE(js_name, method, args, effects, specialization)
#define CONSTRUCTOR(name, arity, handler, construct_handler, effects)
#define METHOD(owner, name, arity, handler, effects)
#define ALIAS(owner, name, target)
#define WELL_KNOWN(name)                                                       \
  define(as_object(constructor), ascii(#name), from_key(well_known_##name()),  \
         0);
#include "tsllvm_intrinsics.def"
#undef WELL_KNOWN
#undef ALIAS
#undef METHOD
#undef CONSTRUCTOR
#undef CONSOLE
  tsaccessor *description = heap_alloc(sizeof *description);
  *description = (tsaccessor){native(symbol_description, "get description", 0),
                              TSV_UNDEFINED};
  define(as_object(prototype), ascii("description"), (uintptr_t)description,
         ACCESSOR | CONFIGURABLE);
  define(as_object(prototype), well_known_toPrimitive(),
         native(symbol_value, "[Symbol.toPrimitive]", 1), CONFIGURABLE);
  define(as_object(prototype), well_known_toStringTag(), from_str(symbol_tag()),
         CONFIGURABLE);
}
