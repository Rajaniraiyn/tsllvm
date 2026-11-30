// Included after the shared locale coercion and canonicalization operations.
typedef tsllvm_icu_locale_builder *(*intl_locale_builder_open)(const char *);
typedef int32_t (*intl_locale_builder_set)(tsllvm_icu_locale_builder *, int32_t,
                                           const char *);
typedef char *(*intl_locale_builder_finish)(tsllvm_icu_locale_builder *);
typedef void (*intl_locale_builder_close)(tsllvm_icu_locale_builder *);

static bool read_locale_options(tsv options, tsllvm_icu_locale_builder *builder,
                                intl_locale_builder_set set) {
  static const char *const keys[] = {
      "language",       "script",    "region",    "calendar", "collation",
      "firstDayOfWeek", "hourCycle", "caseFirst", "numeric",  "numberingSystem",
  };
  static const char *const cycles[] = {"h11", "h12", "h23", "h24"};
  static const char *const cases[] = {"upper", "lower", "false"};
  for (int32_t i = 0; (size_t)i < sizeof keys / sizeof *keys; ++i) {
    const char *key = keys[i];
    const char *setting;
    char *owned = NULL;
    if (i == TSLLVM_LOCALE_OPTION_HOUR_CYCLE ||
        i == TSLLVM_LOCALE_OPTION_CASE_FIRST) {
      bool hour = i == TSLLVM_LOCALE_OPTION_HOUR_CYCLE;
      const char *const *choices = hour ? cycles : cases;
      int32_t index =
          intl_string_option(options, "locale", key, choices, hour ? 4 : 3, -2);
      if (index == -2)
        continue;
      if (index < 0)
        return false;
      setting = choices[index];
    } else {
      tsv value = get_property(options, ascii(key));
      if (value == TSV_EXCEPTION)
        return false;
      if (value == TSV_UNDEFINED)
        continue;
      if (i == TSLLVM_LOCALE_OPTION_NUMERIC) {
        setting = truthy(value) ? "true" : "false";
      } else {
        tsstr *text = to_string(value);
        if (!text)
          return false;
        for (uint32_t j = 0; j < text->len; ++j) {
          if (!text->units[j] || text->units[j] > 0x7f) {
            range_error("Incorrect locale information provided");
            return false;
          }
        }
        owned = copy_intl_locale(from_str(text));
        if (!owned) {
          range_error("ICU error");
          return false;
        }
        setting = owned;
      }
    }
    int32_t valid = set(builder, i, setting);
    free(owned);
    if (!valid) {
      range_error("Incorrect locale information provided");
      return false;
    }
  }
  return true;
}

tsv tsllvm_rt_intl_locale_configure(intl_canonicalizer canonicalize,
                                    intl_locale_builder_open open,
                                    intl_locale_builder_set set,
                                    intl_locale_builder_finish finish,
                                    intl_locale_builder_close close, tsv value,
                                    tsv input_options) {
  tsstr *tag = locale_as_string(value, true);
  if (!tag)
    return TSV_EXCEPTION;
  tsv options = intl_coerce_options(input_options, "Intl.Locale");
  if (options == TSV_EXCEPTION || !locale_constructor_nonempty(tag))
    return TSV_EXCEPTION;
  char *canonical = canonicalize_locale_text(canonicalize, tag, true);
  if (!canonical)
    return TSV_EXCEPTION;
  if (options != TSV_UNDEFINED) {
    tsllvm_icu_locale_builder *builder = open(canonical);
    free(canonical);
    if (!builder)
      return range_error("ICU error");
    bool valid = read_locale_options(options, builder, set);
    canonical = valid ? finish(builder) : NULL;
    close(builder);
    if (!valid)
      return TSV_EXCEPTION;
    if (!canonical)
      return range_error("Incorrect locale information provided");
  }
  tsv result = from_str(str_from_ascii(canonical, strlen(canonical)));
  free(canonical);
  return result;
}
