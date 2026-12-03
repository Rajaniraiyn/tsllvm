tsv tsllvm_rt_realm_global(void);

static tsv eval_call(tsv self, tsv receiver, const tsv *args, uint64_t count,
                     NATIVE_NEW_TARGET) {
  (void)self;
  (void)receiver;
  tsv source = count ? args[0] : TSV_UNDEFINED;
  return is_str(source) ? reject_dynamic_source() : source;
}

static tsv eval_original(const tsv *args, uint64_t count) {
  (void)args;
  (void)count;
  tsllvm_rt_realm_global();
  return realm_eval;
}

static tsv init_eval(void) {
  realm_eval = native(eval_call, "eval", 1);
  return realm_eval;
}

static tsrealm_lexical *find_realm_lexical(tsstr *key) {
  if (RT_LINKED(TSLLVM_LINK_REALMS)) {
    for (tsrealm_lexical *lexical = current_realm()->lexicals; lexical;
         lexical = lexical->next)
      if (str_eq(lexical->name, key))
        return lexical;
  }
  return NULL;
}

static tsv script_declare_lexical(const tsv *args, uint64_t count) {
  (void)count;
  tsrealm *realm = current_realm();
  tsrealm_lexical *lexical = heap_alloc_layout(sizeof *lexical, HEAP_LEAF);
  *lexical = (tsrealm_lexical){.next = realm->lexicals,
                               .name = as_str(args[0]),
                               .value = TSV_HOLE,
                               .constant = args[1] == TSV_TRUE};
  realm->lexicals = lexical;
  // A new binding can shadow a global property while leaving its value
  // available through globalThis. Invalidate any lookup depending on it.
  invalidate_property(as_object(tsllvm_rt_realm_global()), lexical->name);
  return TSV_UNDEFINED;
}

static tsv script_write_lexical(const tsv *args, uint64_t count) {
  (void)count;
  tsrealm_lexical *lexical = find_realm_lexical(as_str(args[0]));
  if (!lexical)
    abort();
  lexical->value = args[1];
  return TSV_UNDEFINED;
}

static tsv script_delete_global(const tsv *args, uint64_t count) {
  (void)count;
  tsstr *key = as_str(args[0]);
  if (find_realm_lexical(key))
    return TSV_FALSE;
  return delete_property(tsllvm_rt_realm_global(), key);
}

static tsv lexical_value(tsrealm_lexical *binding) {
  if (binding->value != TSV_HOLE)
    return binding->value;
  tsstr *message =
      str_concat(ascii("Cannot access '"),
                 str_concat(binding->name, ascii("' before initialization")));
  return throw_boxed_error(REFERENCE_ERROR, from_str(message));
}

// The result encodes a lexical binding, an object binding, or no binding.
static tsv eval_resolve_global(const tsv *args, uint64_t count) {
  (void)count;
  tsstr *key = as_str(args[0]);
  if (find_realm_lexical(key))
    return TSV_TRUE;
  return may_have_property(tsllvm_rt_realm_global(), key) ? TSV_FALSE
                                                          : TSV_UNDEFINED;
}

static tsv eval_assign_global(const tsv *args, uint64_t count) {
  tsstr *key = as_str(args[0]);
  tsv reference = count == 4 ? args[3] : TSV_HOLE;
  tsrealm_lexical *lexical = reference == TSV_HOLE || reference == TSV_TRUE
                                 ? find_realm_lexical(key)
                                 : NULL;
  if (lexical) {
    if (lexical_value(lexical) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    if (lexical->constant) {
      type_error("Assignment to constant variable.");
      return TSV_EXCEPTION;
    }
    lexical->value = args[1];
    return TSV_UNDEFINED;
  }
  tsv global = tsllvm_rt_realm_global();
  bool strict = args[2] == TSV_TRUE;
  if (strict &&
      (reference == TSV_UNDEFINED || !may_have_property(global, key))) {
    tsstr *message = str_concat(key, ascii(" is not defined"));
    return throw_boxed_error(REFERENCE_ERROR, from_str(message));
  }
  return set_property(global, global, key, args[1], strict);
}

static tsv eval_check_global(const tsv *args, uint64_t count) {
  (void)count;
  tsobject *global = as_object(tsllvm_rt_realm_global());
  tsstr *name = as_str(args[0]);
  uint64_t slot = own_slot(global, name);
  enum { DECLARE_VAR, DECLARE_FUNCTION, DECLARE_LEXICAL };
  int kind = (int)to_d(args[1]);
  if (find_realm_lexical(name) ||
      (kind == DECLARE_LEXICAL && slot != MISSING_SLOT &&
       !(slot_flags(global, slot) & CONFIGURABLE))) {
    tsstr *message = str_concat(str_concat(ascii("Identifier '"), name),
                                ascii("' has already been declared"));
    return throw_boxed_error(SYNTAX_ERROR, from_str(message));
  }
  if (kind == DECLARE_LEXICAL)
    return TSV_UNDEFINED;
  if (slot == MISSING_SLOT) {
    if (!global->properties.nonextensible)
      return TSV_UNDEFINED;
  } else if (kind == DECLARE_VAR) {
    return TSV_UNDEFINED;
  } else {
    uint8_t flags = slot_flags(global, slot);
    if (flags & CONFIGURABLE ||
        (flags & (ACCESSOR | WRITABLE | ENUMERABLE)) == (WRITABLE | ENUMERABLE))
      return TSV_UNDEFINED;
  }
  return PROPERTY_ERROR(ascii("Identifier '"), name,
                        ascii("' has already been declared"));
}

static tsv eval_define_global(const tsv *args, uint64_t count) {
  tsobject *global = as_object(tsllvm_rt_realm_global());
  tsstr *name = as_str(args[0]);
  uint64_t slot = own_slot(global, name);
  uint8_t attributes = ENUMERABLE | WRITABLE;
  if (args[1] == TSV_TRUE)
    attributes |= CONFIGURABLE;
  if (slot == MISSING_SLOT) {
    define(global, name, count == 3 ? args[2] : TSV_UNDEFINED, attributes);
  } else if (count == 3) {
    uint8_t flags = slot_flags(global, slot);
    define(global, name, args[2], flags & CONFIGURABLE ? attributes : flags);
  }
  return TSV_UNDEFINED;
}

// The caller owns this dense array. Its values are the completed spread
// arguments, after any user iterator returned or threw.
static tsv matches_dynamic_arguments(const tsv *args, uint64_t count) {
  tsarray *arguments = (tsarray *)as_object(args[0]);
  uint64_t expected = count - 2;
  if (arguments->length < expected ||
      (args[1] == TSV_TRUE && arguments->length != expected))
    return TSV_FALSE;
  for (uint32_t i = 0; i < expected; i++)
    if (!strict_eq(dense_get(arguments, i), args[i + 2]))
      return TSV_FALSE;
  return TSV_TRUE;
}

static tsv matches_dynamic_forwarder(const tsv *args, uint64_t count) {
  (void)count;
  tscode entry = args[1] == TSV_TRUE ? function_apply : function_call;
  return from_bool(is_function(args[0]) && as_function(args[0])->code == entry);
}

static tsv snapshot_apply_arguments(const tsv *args, uint64_t count) {
  (void)count;
  tsv *values = NULL;
  uint64_t length = 0;
  if (!(args[1] == TSV_TRUE && nullish(args[0])) &&
      !argument_list(args[0], &values, &length))
    return TSV_EXCEPTION;
  tsv snapshot = array_new(array_prototype, 0);
  for (uint64_t i = 0; i < length; ++i) {
    if (!create_element(snapshot, i, values[i])) {
      free(values);
      return TSV_EXCEPTION;
    }
  }
  free(values);
  return snapshot;
}
