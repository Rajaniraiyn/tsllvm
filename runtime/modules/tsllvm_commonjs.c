// Loader state lives on the Module record in the shared private slot storage.
static tsprivate *cjs_slot(tsv receiver, tsstr *key) {
  if (!is_object(receiver))
    return NULL;
  return find_private(as_object(receiver)->private_elements, TSV_UNDEFINED,
                      key);
}

static tsv cjs_get_slot(tsv receiver, tsstr *key) {
  tsprivate *slot = cjs_slot(receiver, key);
  return slot ? slot->value : TSV_UNDEFINED;
}

static void cjs_set_slot(tsv receiver, tsstr *key, tsv value) {
  tsprivate *slot = cjs_slot(receiver, key);
  if (slot)
    slot->value = value;
  else if (is_object(receiver))
    add_private(&as_object(receiver)->private_elements, TSV_UNDEFINED, key,
                PRIVATE_FIELD, value);
}

static tsv cjs_take_slot(tsv receiver, tsstr *key) {
  tsprivate *slot = cjs_slot(receiver, key);
  if (!slot)
    return TSV_UNDEFINED;
  tsv value = slot->value;
  slot->value = TSV_UNDEFINED;
  return value;
}

static tsv cjs_parent(tsv receiver) {
  return cjs_get_slot(receiver, ascii("CommonJS first parent"));
}

static void cjs_set_parent(tsv receiver, tsv parent) {
  cjs_set_slot(receiver, ascii("CommonJS first parent"), parent);
}

tsv tsllvm_rt_cjs_executing(tsv receiver) {
  return cjs_get_slot(receiver, ascii("CommonJS executing"));
}

tsv tsllvm_rt_cjs_set_executing(tsv receiver, tsv executing) {
  cjs_set_slot(receiver, ascii("CommonJS executing"), executing);
  return TSV_UNDEFINED;
}

tsv tsllvm_rt_cjs_save_exports(tsv receiver, tsv exports) {
  cjs_set_slot(receiver, ascii("CommonJS evaluated exports"), exports);
  return TSV_UNDEFINED;
}

tsv tsllvm_rt_cjs_take_exports(tsv receiver) {
  return cjs_take_slot(receiver, ascii("CommonJS evaluated exports"));
}

tsv tsllvm_rt_cjs_stage_wrapper(tsv receiver, tsv wrapper) {
  cjs_set_slot(receiver, ascii("CommonJS linked wrapper"), wrapper);
  return TSV_UNDEFINED;
}

tsv tsllvm_rt_cjs_take_wrapper(tsv receiver) {
  return cjs_take_slot(receiver, ascii("CommonJS linked wrapper"));
}

static tsv cjs_get_parent(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)n;
  return cjs_parent(receiver);
}

static tsv cjs_put_parent(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          NATIVE_NEW_TARGET) {
  (void)self;
  cjs_set_parent(receiver, tsllvm_rt_arg(args, n, 0));
  return TSV_UNDEFINED;
}

tsv tsllvm_rt_cjs_install_parent(tsv receiver) {
  tsaccessor *accessor = heap_alloc_layout(sizeof *accessor, HEAP_ACCESSOR);
  *accessor = (tsaccessor){native(cjs_get_parent, "deprecated", 0),
                           native(cjs_put_parent, "deprecated", 0)};
  define(as_object(receiver), ascii("parent"), (uintptr_t)accessor, ACCESSOR);
  return receiver;
}

tsv tsllvm_rt_cjs_child(tsv parent, tsv child, uint64_t mode) {
  if (mode == 0)
    cjs_set_parent(child, parent);
  if (nullish(parent))
    return TSV_UNDEFINED;
  tsv children = get_property(parent, ascii("children"));
  if (children == TSV_EXCEPTION)
    return children;
  if (mode == 2) {
    tsv array = is_array_exotic(children, "IsArray");
    if (array != TSV_TRUE)
      return array;
    tsv index =
        array_index_of(TSV_UNDEFINED, children, &child, 1, TSV_UNDEFINED);
    if (index == TSV_EXCEPTION || to_d(index) < 0)
      return index;
    tsv args[] = {index, from_d(1)};
    return array_splice(TSV_UNDEFINED, children, args, 2, TSV_UNDEFINED);
  }
  if (!truthy(children))
    return TSV_UNDEFINED;
  if (mode == 1) {
    tsv seen =
        array_includes(TSV_UNDEFINED, children, &child, 1, TSV_UNDEFINED);
    if (seen != TSV_FALSE)
      return seen;
  }
  return array_push(TSV_UNDEFINED, children, &child, 1, TSV_UNDEFINED);
}

static tsv cjs_raise_coded(unsigned kind, tsv code, tsv message,
                           tsv require_stack, unsigned stack_flags) {
  error_constructor(kind);
  tsv error = make_error(kind, message, TSV_UNDEFINED);
  define(as_object(error), ascii("code"), code, DATA_PROPERTY);
  if (require_stack != TSV_UNDEFINED)
    define(as_object(error), ascii("requireStack"), require_stack, stack_flags);
  tsllvm_rt_raise(error);
  return TSV_EXCEPTION;
}

static tsv cjs_raise(unsigned kind, const char *code, tsv message,
                     tsv require_stack, unsigned stack_flags) {
  return cjs_raise_coded(kind, from_str(ascii(code)), message, require_stack,
                         stack_flags);
}

static tsv cjs_throw(unsigned kind, const char *code, console_line *text,
                     tsv require_stack, unsigned stack_flags) {
  tsstr *message = str_alloc(text->len);
  memcpy(message->units, text->units, text->len * sizeof(uint16_t));
  dispose_line(text);
  return cjs_raise(kind, code, from_str(message), require_stack, stack_flags);
}

tsv tsllvm_rt_cjs_cycle(tsv message) {
  return cjs_raise(ERROR, "ERR_REQUIRE_CYCLE_MODULE", message, TSV_UNDEFINED,
                   0);
}

tsv tsllvm_rt_cjs_package_error(tsv code, tsv message) {
  return cjs_raise_coded(ERROR, code, message, TSV_UNDEFINED, 0);
}

static bool cjs_describe_value(console_line *text, tsv value) {
  if (is_function(value)) {
    tsv name = get_property(value, key_name());
    if (name == TSV_EXCEPTION)
      return false;
    tsstr *string = to_string(name);
    if (!string)
      return false;
    put_cstr(text, "function ");
    put_str(text, string);
  } else if (is_object(value)) {
    tsv constructor = get_property(value, key_constructor());
    if (constructor == TSV_EXCEPTION)
      return false;
    tsv name = nullish(constructor) ? TSV_UNDEFINED
                                    : get_property(constructor, key_name());
    if (name == TSV_EXCEPTION)
      return false;
    if (is_str(name) && as_str(name)->len) {
      put_cstr(text, "an instance of ");
      put_str(text, as_str(name));
    } else {
      put_inspect_object(text, value, 0, 3, 80, false);
    }
  } else if (nullish(value)) {
    put_str(text, diagnostic_value(value));
  } else {
    put_cstr(text, is_num(value)      ? "type number ("
                   : is_bigint(value) ? "type bigint ("
                   : is_symbol(value) ? "type symbol ("
                                      : "type boolean (");
    put_inspect(text, value);
    put_unit(text, ')');
  }
  return true;
}

static tsv cjs_validate_argument(tsv argument, bool resolve) {
  if (is_str(argument) && (resolve || as_str(argument)->len))
    return argument;
  CONSOLE_LINE(message);
  if (is_str(argument)) {
    put_cstr(&message,
             "The argument 'id' must be a non-empty string. Received ''");
    return cjs_throw(TYPE_ERROR, "ERR_INVALID_ARG_VALUE", &message,
                     TSV_UNDEFINED, 0);
  }
  put_cstr(&message,
           resolve
               ? "The \"request\" argument must be of type string. Received "
               : "The \"id\" argument must be of type string. Received ");
  if (!cjs_describe_value(&message, argument)) {
    dispose_line(&message);
    return TSV_EXCEPTION;
  }
  return cjs_throw(TYPE_ERROR, "ERR_INVALID_ARG_TYPE", &message, TSV_UNDEFINED,
                   0);
}

tsv tsllvm_rt_cjs_validate(tsv argument) {
  return cjs_validate_argument(argument, false);
}

tsv tsllvm_rt_cjs_validate_resolve(tsv argument) {
  return cjs_validate_argument(argument, true);
}

static tsv cjs_require_stack(tsv parent) {
  tsv stack = tsllvm_rt_array_new();
  for (tsv cursor = parent; truthy(cursor); cursor = cjs_parent(cursor)) {
    tsv name = get_property(cursor, ascii("filename"));
    if (name == TSV_EXCEPTION)
      return name;
    if (!truthy(name))
      name = get_property(cursor, ascii("id"));
    if (name == TSV_EXCEPTION ||
        tsllvm_rt_array_append(stack, name) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
  }
  return stack;
}

static bool cjs_append_require_stack(console_line *message, tsv stack,
                                     tsv parent) {
  if (!truthy(parent))
    return true;
  tsv separator = from_str(ascii("\n- "));
  tsv lines = array_join(TSV_UNDEFINED, stack, &separator, 1, TSV_UNDEFINED);
  if (lines == TSV_EXCEPTION) {
    dispose_line(message);
    return false;
  }
  put_cstr(message, "\nRequire stack:\n- ");
  put_str(message, as_str(lines));
  return true;
}

tsv tsllvm_rt_cjs_missing(tsv parent, tsv request) {
  tsv stack = cjs_require_stack(parent);
  if (stack == TSV_EXCEPTION)
    return stack;
  CONSOLE_LINE(message);
  put_cstr(&message, "Cannot find module '");
  put_str(&message, as_str(request));
  put_unit(&message, '\'');
  if (!cjs_append_require_stack(&message, stack, parent))
    return TSV_EXCEPTION;
  return cjs_throw(ERROR, "MODULE_NOT_FOUND", &message, stack, DATA_PROPERTY);
}

tsv tsllvm_rt_cjs_async_module(tsv parent, tsv filename) {
  tsv stack = cjs_require_stack(parent);
  if (stack == TSV_EXCEPTION)
    return stack;
  CONSOLE_LINE(message);
  put_cstr(&message,
           "require() cannot be used on an ESM graph with top-level await. "
           "Use import() instead. To see where the top-level await comes from, "
           "use --experimental-print-required-tla.\nRequired module: ");
  put_str(&message, as_str(filename));
  if (!cjs_append_require_stack(&message, stack, parent))
    return TSV_EXCEPTION;
  return cjs_throw(ERROR, "ERR_REQUIRE_ASYNC_MODULE", &message, stack,
                   WRITABLE | CONFIGURABLE);
}
