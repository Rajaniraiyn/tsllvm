// RegExp and String protocol entries share native property and call dispatch.
#include "tsllvm_regexp_dynamic.c"

static tsv builtin_RegExpStringIteratorPrototype;

static tsv is_regexp_value(tsv value) {
  if (!is_object(value))
    return TSV_FALSE;
  tsv match = get_property(value, well_known_match());
  if (match == TSV_EXCEPTION)
    return match;
  return from_bool(match == TSV_UNDEFINED ? is_regexp(value) : truthy(match));
}

static bool rx_has_flag(const tsstr *flags, uint16_t flag) {
  for (uint32_t i = 0; i < flags->len; i++)
    if (flags->units[i] == flag)
      return true;
  return false;
}

static bool rx_unicode_flags(const tsstr *flags) {
  return rx_has_flag(flags, 'u') || rx_has_flag(flags, 'v');
}

static uint64_t rx_advance(const tsstr *input, uint64_t index, bool unicode) {
  if (unicode && index + 1 < input->len && rx_high(input->units[index]) &&
      rx_low(input->units[index + 1]))
    return index + 2;
  return index + 1;
}

static bool rx_length(tsv value, uint64_t *result) {
  double number;
  if (value == TSV_EXCEPTION || !numeric_argument(value, &number))
    return false;
  *result =
      (uint64_t)fmin(fmax(integer_or_zero(number), 0), 9007199254740991.0);
  return true;
}

static bool rx_set_index(tsv receiver, tsv value) {
  return tsllvm_rt_object_set(receiver, from_str(rx_last_index()), value, 1) !=
         TSV_EXCEPTION;
}

static bool rx_advance_index(tsv receiver, tsstr *input, bool unicode) {
  uint64_t index;
  return rx_length(get_property(receiver, rx_last_index()), &index) &&
         rx_set_index(receiver, from_d(rx_advance(input, index, unicode)));
}

static tsstr *rx_input(tsv receiver, tsv argument, const char *method) {
  if (is_object(receiver))
    return to_string(argument);
  PROPERTY_ERROR(ascii("Method RegExp.prototype.@@"), ascii(method),
                 ascii(" called on incompatible receiver "),
                 diagnostic_value(receiver));
  return NULL;
}

static tsstr *rx_read_flags(tsv receiver) {
  tsv value = get_property(receiver, rx_flags_key());
  return value == TSV_EXCEPTION ? NULL : to_string(value);
}

static tsv rx_element(tsv receiver, uint64_t index) {
  return get_property(receiver, num_to_str((double)index));
}

static tsstr *rx_match_string(tsv result) {
  tsv value = rx_element(result, 0);
  return value == TSV_EXCEPTION ? NULL : to_string(value);
}

static int32_t rx_empty(rx_state *state) {
  (void)state;
  return 1;
}

static tsv rx_new_empty(uint8_t flags) {
  return tsllvm_rt_regexp_new(rx_empty, (const uint8_t *)"", 0, flags, 2, 0, 0,
                              "");
}

static bool rx_parse_flags(const tsstr *text, uint8_t *flags) {
  *flags = 0;
  for (uint32_t i = 0; i < text->len; i++) {
    uint8_t bit = 0;
    for (size_t j = 0; j < sizeof regexp_flags / sizeof *regexp_flags; j++)
      if (text->units[i] == regexp_flags[j].letter)
        bit = regexp_flags[j].bit;
    if (!bit || (*flags & bit))
      goto invalid;
    *flags |= bit;
  }
  if ((*flags & (RX_UNICODE | RX_UNICODE_SETS)) !=
      (RX_UNICODE | RX_UNICODE_SETS))
    return true;
invalid:;
  tsstr *message = str_concat(
      ascii("Invalid flags supplied to RegExp constructor '"), (tsstr *)text);
  message = message ? str_concat(message, ascii("'")) : NULL;
  if (message) {
    tsllvm_rt_error_constructor(SYNTAX_ERROR);
    tsllvm_rt_raise(make_error(SYNTAX_ERROR, from_str(message), TSV_UNDEFINED));
  }
  return false;
}

static tsv rx_construct(tsv self, const tsv *args, uint64_t n, tsv new_target,
                        tsllvm_regexp_compiler *compiler) {
  if (self == TSV_UNDEFINED)
    self = builtin_RegExp;
  tsv pattern = tsllvm_rt_arg(args, n, 0);
  tsv flag_value = tsllvm_rt_arg(args, n, 1);
  tsv regexp = is_regexp_value(pattern);
  if (regexp == TSV_EXCEPTION)
    return regexp;
  if (new_target == TSV_UNDEFINED && regexp == TSV_TRUE &&
      flag_value == TSV_UNDEFINED) {
    tsv constructor = get_property(pattern, key_constructor());
    if (constructor == TSV_EXCEPTION)
      return constructor;
    if (constructor == self)
      return pattern;
  }

  tsv proto = builtin_RegExpPrototype;
  if (new_target != TSV_UNDEFINED) {
    tsv value = get_property(new_target, key_prototype());
    if (value == TSV_EXCEPTION)
      return value;
    if (is_object(value))
      proto = value;
  }

  tsregexp *original = is_regexp(pattern) ? as_regexp(pattern) : NULL;
  if (!original && regexp == TSV_TRUE) {
    tsv source = get_property(pattern, rx_source_key());
    if (source == TSV_EXCEPTION)
      return source;
    if (flag_value == TSV_UNDEFINED) {
      flag_value = get_property(pattern, rx_flags_key());
      if (flag_value == TSV_EXCEPTION)
        return flag_value;
    }
    pattern = source;
  }
  tsstr *source =
      !original && pattern != TSV_UNDEFINED ? to_string(pattern) : NULL;
  if (!original && pattern != TSV_UNDEFINED && !source)
    return TSV_EXCEPTION;
  uint8_t flags = original ? original->flags : 0;
  if (flag_value != TSV_UNDEFINED) {
    tsstr *text = to_string(flag_value);
    if (!text || !rx_parse_flags(text, &flags))
      return TSV_EXCEPTION;
  }
  // These three flags affect the wrapper only. Compiled matching uses the
  // other flags and can share its entry across wrapper-only changes.
  uint8_t matcher_flags = ~(RX_INDICES | RX_GLOBAL | RX_STICKY);
  if (original && ((original->flags ^ flags) & matcher_flags) == 0) {
    tsregexp *copy = heap_alloc(sizeof *copy);
    *copy = *original;
    copy->object = (tsobject){.header = {0, 0, TSV_HEAP_REGEXP},
                              .properties = {.prototype = proto}};
    copy->flags = flags;
    define(&copy->object, rx_last_index(), from_d(0), WRITABLE);
    tsv value = (uintptr_t)copy;
#if !TSV_USE_JSC
    value |= TSV_NANBOX_OBJECT;
#endif
    return value;
  }
  if (!original && (!source || !source->len)) {
    tsv value = rx_new_empty(flags);
    as_object(value)->properties.prototype = proto;
    return value;
  }
  if (compiler)
    return rx_compile(compiler, original ? original->pattern : source, flags,
                      proto);
  type_error("Dynamic RegExp constructor pattern or matcher flags require a "
             "compiled matcher");
  return TSV_EXCEPTION;
}

static tsv rx_constructor(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          tsv new_target) {
  (void)receiver;
  return rx_construct(self, args, n, new_target, NULL);
}

tsv tsllvm_rt_regexp_dynamic(tsllvm_regexp_compiler *compiler, tsv pattern,
                             tsv flags, uint64_t construct) {
  init_intrinsics();
  tsv args[] = {pattern, flags};
  return rx_construct(builtin_RegExp, args, 2,
                      construct ? builtin_RegExp : TSV_UNDEFINED, compiler);
}

static tsv rx_species(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)n;
  return receiver;
}

static tsv rx_species_constructor(tsv receiver) {
  tsv constructor = get_property(receiver, key_constructor());
  if (constructor == TSV_EXCEPTION)
    return constructor;
  if (constructor == TSV_UNDEFINED)
    return builtin_RegExp;
  if (!is_object(constructor)) {
    type_error("The .constructor property is not an object");
    return TSV_EXCEPTION;
  }
  tsv species = get_property(constructor, well_known_species());
  if (species == TSV_EXCEPTION)
    return species;
  if (nullish(species))
    return builtin_RegExp;
  if (is_constructor(species))
    return species;
  type_error("object.constructor[Symbol.species] is not a constructor");
  return TSV_EXCEPTION;
}

static tsv rx_match(tsv self, tsv receiver, const tsv *args, uint64_t n,
                    NATIVE_NEW_TARGET) {
  (void)self;
  tsstr *input = rx_input(receiver, tsllvm_rt_arg(args, n, 0), "match");
  tsstr *flags = input ? rx_read_flags(receiver) : NULL;
  if (!flags)
    return TSV_EXCEPTION;
  if (!rx_has_flag(flags, 'g'))
    return rx_regexp_exec(receiver, input, RX_EXEC_ARRAY);
  if (!rx_set_index(receiver, from_d(0)))
    return TSV_EXCEPTION;
  bool unicode = rx_unicode_flags(flags);
  tsv array = TSV_NULL;
  for (;;) {
    tsv result = rx_regexp_exec(receiver, input, RX_EXEC_TEXT);
    if (result == TSV_NULL)
      return array;
    if (result == TSV_EXCEPTION)
      return result;
    tsstr *matched = is_str(result) ? as_str(result) : rx_match_string(result);
    if (!matched)
      return TSV_EXCEPTION;
    if (array == TSV_NULL)
      array = tsllvm_rt_array_new();
    if (tsllvm_rt_array_append(array, from_str(matched)) == TSV_EXCEPTION ||
        (!matched->len && !rx_advance_index(receiver, input, unicode)))
      return TSV_EXCEPTION;
  }
}

static tsv rx_search(tsv self, tsv receiver, const tsv *args, uint64_t n,
                     NATIVE_NEW_TARGET) {
  (void)self;
  tsstr *input = rx_input(receiver, tsllvm_rt_arg(args, n, 0), "search");
  if (!input)
    return TSV_EXCEPTION;
  tsv previous = get_property(receiver, rx_last_index());
  if (previous == TSV_EXCEPTION ||
      (!same_value(previous, from_d(0)) && !rx_set_index(receiver, from_d(0))))
    return TSV_EXCEPTION;
  tsv result = rx_regexp_exec(receiver, input, RX_EXEC_INDEX);
  if (result == TSV_EXCEPTION)
    return result;
  tsv current = get_property(receiver, rx_last_index());
  if (current == TSV_EXCEPTION ||
      (!same_value(current, previous) && !rx_set_index(receiver, previous)))
    return TSV_EXCEPTION;
  if (result == TSV_NULL)
    return from_d(-1);
  return is_num(result) ? result : get_property(result, rx_index_key());
}

typedef struct {
  tsobject object;
  tsv matcher;
  tsstr *input;
  bool global, unicode, done;
} tsregexp_iterator;

static tsv rx_iterator_next(tsv self, tsv receiver, const tsv *args, uint64_t n,
                            NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)n;
  if (!is_object(receiver) ||
      as_object(receiver)->header.kind != TSV_HEAP_REGEXP_ITERATOR)
    return PROPERTY_ERROR(ascii("Method %RegExpStringIterator%.prototype.next "
                                "called on incompatible receiver "),
                          diagnostic_value(receiver));
  tsregexp_iterator *iterator = (tsregexp_iterator *)as_object(receiver);
  tsv value = TSV_UNDEFINED;
  bool done = iterator->done;
  if (!done) {
    tsv result =
        rx_regexp_exec(iterator->matcher, iterator->input, RX_EXEC_ARRAY);
    if (result == TSV_EXCEPTION)
      return result;
    if (result == TSV_NULL) {
      iterator->done = done = true;
    } else {
      value = result;
      if (!iterator->global) {
        iterator->done = true;
      } else {
        tsstr *matched = rx_match_string(result);
        if (!matched || (!matched->len &&
                         !rx_advance_index(iterator->matcher, iterator->input,
                                           iterator->unicode)))
          return TSV_EXCEPTION;
      }
    }
  }
  return iterator_result(value, done);
}

static tsv rx_match_all(tsv self, tsv receiver, const tsv *args, uint64_t n,
                        NATIVE_NEW_TARGET) {
  (void)self;
  tsstr *input = rx_input(receiver, tsllvm_rt_arg(args, n, 0), "matchAll");
  if (!input)
    return TSV_EXCEPTION;
  tsv species = rx_species_constructor(receiver);
  tsstr *flags = species != TSV_EXCEPTION ? rx_read_flags(receiver) : NULL;
  if (!flags)
    return TSV_EXCEPTION;
  tsv arguments[] = {receiver, from_str(flags)};
  tsv matcher = construct(species, species, arguments, 2);
  uint64_t index;
  if (matcher == TSV_EXCEPTION ||
      !rx_length(get_property(receiver, rx_last_index()), &index) ||
      !rx_set_index(matcher, from_d(index)))
    return TSV_EXCEPTION;
  tsregexp_iterator *iterator = heap_alloc(sizeof *iterator);
  *iterator = (tsregexp_iterator){
      .object = {.header = {0, 0, TSV_HEAP_REGEXP_ITERATOR},
                 .properties = {.prototype =
                                    builtin_RegExpStringIteratorPrototype}},
      .matcher = matcher,
      .input = input,
      .global = rx_has_flag(flags, 'g'),
      .unicode = rx_unicode_flags(flags),
  };
  tsv value = (uintptr_t)iterator;
#if !TSV_USE_JSC
  value |= TSV_NANBOX_OBJECT;
#endif
  return value;
}

static tsv rx_split(tsv self, tsv receiver, const tsv *args, uint64_t n,
                    NATIVE_NEW_TARGET) {
  (void)self;
  tsstr *input = rx_input(receiver, tsllvm_rt_arg(args, n, 0), "split");
  if (!input)
    return TSV_EXCEPTION;
  tsv species = rx_species_constructor(receiver);
  tsstr *flags = species != TSV_EXCEPTION ? rx_read_flags(receiver) : NULL;
  if (!flags)
    return TSV_EXCEPTION;
  bool unicode = rx_unicode_flags(flags);
  if (!rx_has_flag(flags, 'y')) {
    flags = str_concat(flags, ascii("y"));
    if (!flags)
      return TSV_EXCEPTION;
  }
  tsv arguments[] = {receiver, from_str(flags)};
  tsv splitter = construct(species, species, arguments, 2);
  if (splitter == TSV_EXCEPTION)
    return splitter;
  tsv limit = tsllvm_rt_arg(args, n, 1);
  uint32_t maximum = UINT32_MAX;
  if (limit != TSV_UNDEFINED) {
    double number;
    if (!numeric_argument(limit, &number))
      return TSV_EXCEPTION;
    maximum = (uint32_t)to_int32(number);
  }
  tsv array = tsllvm_rt_array_new();
  if (!maximum)
    return array;
  if (!input->len) {
    tsv result = rx_regexp_exec(splitter, input, RX_EXEC_BOOLEAN);
    if (result == TSV_EXCEPTION)
      return result;
    return result == TSV_NULL ? tsllvm_rt_array_append(array, from_str(input))
                              : array;
  }
  uint64_t end = 0, search = 0;
  uint32_t count = 0;
  while (search < input->len) {
    if (!rx_set_index(splitter, from_d(search)))
      return TSV_EXCEPTION;
    tsv result = rx_regexp_exec(splitter, input, RX_EXEC_ARRAY);
    if (result == TSV_EXCEPTION)
      return result;
    uint64_t next = end;
    if (result != TSV_NULL) {
      if (!rx_length(get_property(splitter, rx_last_index()), &next))
        return TSV_EXCEPTION;
      if (next > input->len)
        next = input->len;
    }
    if (next == end) {
      search = rx_advance(input, search, unicode);
      continue;
    }
    if (tsllvm_rt_array_append(
            array, from_str(string_slice(input, end, search))) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    if (++count == maximum)
      return array;
    end = next;
    uint64_t length;
    if (!rx_length(get_property(result, key_length()), &length))
      return TSV_EXCEPTION;
    for (uint64_t i = 1; i < length; i++) {
      tsv capture = rx_element(result, i);
      if (capture == TSV_EXCEPTION ||
          tsllvm_rt_array_append(array, capture) == TSV_EXCEPTION)
        return TSV_EXCEPTION;
      if (++count == maximum)
        return array;
    }
    search = end;
  }
  return tsllvm_rt_array_append(array,
                                from_str(string_slice(input, end, input->len)));
}

typedef struct {
  uint16_t *units;
  uint32_t length, capacity;
} rx_string_builder;

static bool rx_append_range(rx_string_builder *out, const tsstr *source,
                            uint32_t start, uint32_t end) {
  uint32_t count = end - start;
  if (!count)
    return true;
  if (count > MAX_STRING_LENGTH - out->length) {
    string_range_error("Invalid string length");
    return false;
  }
  uint32_t need = out->length + count;
  if (need > out->capacity) {
    uint32_t capacity = out->capacity ? out->capacity * 2 : 32;
    out->capacity = capacity < need ? need : capacity;
    if (out->capacity > MAX_STRING_LENGTH)
      out->capacity = MAX_STRING_LENGTH;
    out->units = xrealloc(out->units, out->capacity * sizeof *out->units);
  }
  memcpy(out->units + out->length, source->units + start,
         count * sizeof *out->units);
  out->length = need;
  return true;
}

static bool rx_append(rx_string_builder *out, const tsstr *value) {
  return rx_append_range(out, value, 0, value->len);
}

static tsv rx_finish_string(rx_string_builder *out, bool success) {
  tsv result = TSV_EXCEPTION;
  if (success) {
    tsstr *text = out->length ? str_alloc(out->length) : empty_string();
    if (out->length)
      memcpy(text->units, out->units, out->length * sizeof *out->units);
    result = from_str(text);
  }
  free(out->units);
  return result;
}

static bool rx_is_digit(uint16_t unit) { return unit >= '0' && unit <= '9'; }

static bool rx_substitution(rx_string_builder *out, tsstr *replacement,
                            tsstr *matched, tsstr *input, uint32_t position,
                            const tsv *captures, uint64_t count, tsv groups) {
  uint32_t start = 0;
  for (uint32_t i = 0; i + 1 < replacement->len; i++) {
    if (replacement->units[i] != '$')
      continue;
    uint32_t end = i + 2;
    uint16_t token = replacement->units[i + 1];
    const tsstr *piece = NULL;
    uint32_t first = 0, last = 0;
    if (token == '$') {
      piece = replacement;
      first = i;
      last = i + 1;
    } else if (token == '&') {
      piece = matched;
      last = matched->len;
    } else if (token == '`') {
      piece = input;
      last = position;
    } else if (token == '\'') {
      piece = input;
      first = position + matched->len;
      if (first > input->len)
        first = input->len;
      last = input->len;
    } else if (rx_is_digit(token)) {
      uint32_t capture = token - '0';
      if (end < replacement->len && rx_is_digit(replacement->units[end])) {
        uint32_t pair = capture * 10 + replacement->units[end] - '0';
        if (pair <= count) {
          capture = pair;
          end++;
        }
      }
      if (!capture || capture > count)
        continue;
      tsv value = captures[capture - 1];
      piece = value == TSV_UNDEFINED ? empty_string() : as_str(value);
      last = piece->len;
    } else if (token == '<' && groups != TSV_UNDEFINED) {
      uint32_t close = end;
      while (close < replacement->len && replacement->units[close] != '>')
        close++;
      if (close == replacement->len)
        continue;
      tsv value = get_property(groups, string_slice(replacement, end, close));
      if (value == TSV_EXCEPTION)
        return false;
      piece = value == TSV_UNDEFINED ? empty_string() : to_string(value);
      if (!piece)
        return false;
      last = piece->len;
      end = close + 1;
    } else {
      continue;
    }
    if (!rx_append_range(out, replacement, start, i) ||
        !rx_append_range(out, piece, first, last))
      return false;
    start = end;
    i = end - 1;
  }
  return rx_append_range(out, replacement, start, replacement->len);
}

static bool rx_replacement(rx_string_builder *out, tsv replacer,
                           tsstr *replacement, tsstr *input, tsv match,
                           tsstr *literal, uint32_t position,
                           uint32_t *source_position) {
  uint64_t count = 0;
  tsstr *matched = literal;
  if (!literal) {
    if (!rx_length(get_property(match, key_length()), &count))
      return false;
    count -= count != 0;
    matched = rx_match_string(match);
    if (!matched)
      return false;
    tsv index = get_property(match, rx_index_key());
    double number;
    if (index == TSV_EXCEPTION || !numeric_argument(index, &number))
      return false;
    position = clamp_index(integer_or_zero(number), input->len);
  }
  tsv *arguments = xrealloc(NULL, (count + 4) * sizeof *arguments);
  bool success = false;
  for (uint64_t i = 0; i < count; i++) {
    tsv value = rx_element(match, i + 1);
    if (value == TSV_EXCEPTION)
      goto cleanup;
    if (value != TSV_UNDEFINED) {
      tsstr *string = to_string(value);
      if (!string)
        goto cleanup;
      value = from_str(string);
    }
    arguments[i + 1] = value;
  }
  tsv groups = literal ? TSV_UNDEFINED : get_property(match, rx_groups_key());
  if (groups == TSV_EXCEPTION)
    goto cleanup;
  if (!replacement) {
    arguments[0] = from_str(matched);
    arguments[count + 1] = from_d(position);
    arguments[count + 2] = from_str(input);
    arguments[count + 3] = groups;
    tsv value = as_function(replacer)->code(
        replacer, TSV_UNDEFINED, arguments,
        count + 3 + (groups != TSV_UNDEFINED), TSV_UNDEFINED);
    replacement = value != TSV_EXCEPTION ? to_string(value) : NULL;
    if (!replacement)
      goto cleanup;
    success = position < *source_position ||
              (rx_append_range(out, input, *source_position, position) &&
               rx_append(out, replacement));
  } else {
    if (groups != TSV_UNDEFINED) {
      groups = to_object(groups);
      if (groups == TSV_EXCEPTION)
        goto cleanup;
    }
    // Even an overlapping custom result can observe named capture getters.
    rx_string_builder ignored = {0};
    rx_string_builder *target = position < *source_position ? &ignored : out;
    success = (target == &ignored ||
               rx_append_range(out, input, *source_position, position)) &&
              rx_substitution(target, replacement, matched, input, position,
                              arguments + 1, count, groups);
    free(ignored.units);
  }
  if (position >= *source_position)
    *source_position = position + matched->len;
cleanup:
  free(arguments);
  return success;
}

static tsv rx_replace(tsv self, tsv receiver, const tsv *args, uint64_t n,
                      NATIVE_NEW_TARGET) {
  (void)self;
  tsstr *input = rx_input(receiver, tsllvm_rt_arg(args, n, 0), "replace");
  if (!input)
    return TSV_EXCEPTION;
  tsv replacer = tsllvm_rt_arg(args, n, 1);
  tsstr *replacement = is_function(replacer) ? NULL : to_string(replacer);
  if (!replacement && !is_function(replacer))
    return TSV_EXCEPTION;
  tsstr *flags = rx_read_flags(receiver);
  if (!flags)
    return TSV_EXCEPTION;
  bool global = rx_has_flag(flags, 'g');
  bool unicode = rx_unicode_flags(flags);
  if (global && !rx_set_index(receiver, from_d(0)))
    return TSV_EXCEPTION;

  tsv single;
  tsv *matches = &single;
  size_t length = 0, capacity = 1;
  tsv status = TSV_EXCEPTION;
  do {
    tsv result = rx_regexp_exec(receiver, input, RX_EXEC_ARRAY);
    if (result == TSV_EXCEPTION)
      goto cleanup;
    if (result == TSV_NULL)
      break;
    if (length == capacity) {
      if (matches == &single) {
        matches = xrealloc(NULL, 8 * sizeof *matches);
        matches[0] = single;
        capacity = 8;
      } else {
        capacity *= 2;
        matches = xrealloc(matches, capacity * sizeof *matches);
      }
    }
    matches[length++] = result;
    if (global) {
      tsstr *matched = rx_match_string(result);
      if (!matched ||
          (!matched->len && !rx_advance_index(receiver, input, unicode)))
        goto cleanup;
    }
  } while (global);

  if (!length) {
    status = from_str(input);
  } else {
    rx_string_builder out = {0};
    uint32_t position = 0;
    bool success = true;
    for (size_t i = 0; success && i < length; i++)
      success = rx_replacement(&out, replacer, replacement, input, matches[i],
                               NULL, 0, &position);
    if (success && position < input->len)
      success = rx_append_range(&out, input, position, input->len);
    status = rx_finish_string(&out, success);
  }
cleanup:
  if (matches != &single)
    free(matches);
  return status;
}

static tsv string_symbol_method(tsv value, tsstr *key,
                                bool property_error_style) {
  if (nullish(value))
    return TSV_UNDEFINED;
  uint64_t cache = 0;
  tsv method = tsllvm_rt_object_get(value, from_key(key), &cache);
  if (method == TSV_EXCEPTION)
    return method;
  if (nullish(method))
    return TSV_UNDEFINED;
  if (is_function(method))
    return method;
  if (property_error_style)
    return PROPERTY_ERROR(ascii("'"), diagnostic_value(method),
                          ascii("' returned for property '"), key,
                          ascii("' of object '"), diagnostic_value(value),
                          ascii("' is not a function"));
  return PROPERTY_ERROR(is_num(method)      ? ascii("number ")
                        : is_str(method)    ? ascii("string ")
                        : is_object(method) ? ascii("object ")
                        : method == TSV_TRUE || method == TSV_FALSE
                            ? ascii("boolean ")
                            : ascii("symbol "),
                        diagnostic_value(method), ascii(" is not a function"));
}

static bool string_regexp_global(tsv value, const char *method) {
  tsv regexp = is_regexp_value(value);
  if (regexp == TSV_EXCEPTION)
    return false;
  if (regexp == TSV_FALSE)
    return true;
  tsv flag_value = get_property(value, rx_flags_key());
  if (flag_value == TSV_EXCEPTION)
    return false;
  if (nullish(flag_value)) {
    if (!strcmp(method, "matchAll"))
      type_error("The .flags property of the argument to "
                 "String.prototype.matchAll cannot be null or undefined");
    else
      type_error("String.prototype.replaceAll called on null or undefined");
    return false;
  }
  tsstr *flags = to_string(flag_value);
  if (!flags)
    return false;
  if (rx_has_flag(flags, 'g'))
    return true;
  PROPERTY_ERROR(ascii("String.prototype."), ascii(method),
                 ascii(" called with a non-global RegExp argument"));
  return false;
}

static tsv string_pattern(tsv self, tsv receiver, tsv value, tsstr *key,
                          bool all) {
  if (nullish(receiver)) {
    string_receiver(self, receiver);
    return TSV_EXCEPTION;
  }
  if (all && !string_regexp_global(value, "matchAll"))
    return TSV_EXCEPTION;
  tsv method = string_symbol_method(value, key, !all);
  if (method == TSV_EXCEPTION)
    return method;
  if (method != TSV_UNDEFINED)
    return as_function(method)->code(method, value, &receiver, 1,
                                     TSV_UNDEFINED);

  tsstr *text = to_string(receiver);
  if (!text)
    return TSV_EXCEPTION;
  tsstr *pattern = value == TSV_UNDEFINED ? empty_string() : to_string(value);
  if (!pattern)
    return TSV_EXCEPTION;
  if (pattern->len) {
    type_error("Dynamic String RegExp pattern requires a compiled matcher");
    return TSV_EXCEPTION;
  }
  tsv regexp = rx_new_empty(all ? RX_GLOBAL : 0);
  tsv argument = from_str(text);
  method = get_property(regexp, key);
  if (method == TSV_EXCEPTION)
    return method;
  if (!is_function(method)) {
    type_error("RegExp symbol method is not callable");
    return TSV_EXCEPTION;
  }
  return as_function(method)->code(method, regexp, &argument, 1, TSV_UNDEFINED);
}

#define STRING_PATTERN(name, symbol, all)                                      \
  static tsv string_##name(tsv self, tsv receiver, const tsv *args,            \
                           uint64_t n, NATIVE_NEW_TARGET) {                    \
    return string_pattern(self, receiver, tsllvm_rt_arg(args, n, 0),           \
                          well_known_##symbol(), all);                         \
  }
STRING_PATTERN(match, match, false)
STRING_PATTERN(match_all, matchAll, true)
STRING_PATTERN(regex_search, search, false)
#undef STRING_PATTERN

static tsv string_replace_impl(tsv self, tsv receiver, const tsv *args,
                               uint64_t n, bool all) {
  if (nullish(receiver)) {
    string_receiver(self, receiver);
    return TSV_EXCEPTION;
  }
  tsv search = tsllvm_rt_arg(args, n, 0);
  tsv replacer = tsllvm_rt_arg(args, n, 1);
  if (all && !string_regexp_global(search, "replaceAll"))
    return TSV_EXCEPTION;
  tsv method = string_symbol_method(search, well_known_replace(), all);
  if (method == TSV_EXCEPTION)
    return method;
  if (method != TSV_UNDEFINED) {
    tsv arguments[] = {receiver, replacer};
    return as_function(method)->code(method, search, arguments, 2,
                                     TSV_UNDEFINED);
  }
  tsstr *input = to_string(receiver);
  tsstr *needle = input ? to_string(search) : NULL;
  if (!needle)
    return TSV_EXCEPTION;
  tsstr *replacement = is_function(replacer) ? NULL : to_string(replacer);
  if (!replacement && !is_function(replacer))
    return TSV_EXCEPTION;
  uint32_t position = 0;
  rx_string_builder out = {0};
  bool success = true;
  if (needle->len <= input->len) {
    uint32_t step = needle->len ? needle->len : 1;
    for (uint32_t i = 0; i <= input->len - needle->len;) {
      if (!units_at(input, needle, i)) {
        i++;
        continue;
      }
      success = rx_replacement(&out, replacer, replacement, input,
                               TSV_UNDEFINED, needle, i, &position);
      if (!success || !all)
        break;
      i += step;
    }
  }
  if (success)
    success = rx_append_range(&out, input, position, input->len);
  return rx_finish_string(&out, success);
}

static tsv string_replace(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          NATIVE_NEW_TARGET) {
  return string_replace_impl(self, receiver, args, n, false);
}

static tsv string_replace_all(tsv self, tsv receiver, const tsv *args,
                              uint64_t n, NATIVE_NEW_TARGET) {
  return string_replace_impl(self, receiver, args, n, true);
}
