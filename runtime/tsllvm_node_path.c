// POSIX and Windows lexical paths share UTF-16 components and root parsing.
// Path operations preserve unpaired UTF-16 code units.
typedef struct {
  tsstr *volume;
  uint32_t end;
  bool absolute;
} tsnode_root;

static bool node_path_sep(uint16_t unit, bool windows) {
  return unit == '/' || (windows && unit == '\\');
}

static bool node_drive_letter(uint16_t unit) {
  unit |= 'a' - 'A';
  return unit >= 'a' && unit <= 'z';
}

static tsstr *node_path_slice(const tsstr *text, uint32_t start, uint32_t end) {
  if (start >= end)
    return empty_string();
  tsstr *result = str_alloc(end - start);
  memcpy(result->units, text->units + start, (end - start) * sizeof(uint16_t));
  return result;
}

static tsnode_root node_path_root(tsstr *path, bool windows) {
  tsnode_root root = {.volume = empty_string()};
  if (!path->len)
    return root;
  const uint16_t *units = path->units;
  if (node_path_sep(units[0], windows)) {
    root.absolute = true;
    root.end = 1;
    if (!windows || path->len < 3 || !node_path_sep(units[1], true))
      return root;
    uint32_t server = 2, share = server;
    while (share < path->len && !node_path_sep(units[share], true))
      ++share;
    if (share == server || share == path->len)
      return root;
    uint32_t server_end = share;
    while (share < path->len && node_path_sep(units[share], true))
      ++share;
    uint32_t end = share;
    while (end < path->len && !node_path_sep(units[end], true))
      ++end;
    if (end == share)
      return root;
    CONSOLE_LINE(device);
    put_cstr(&device, "\\\\");
    put_units(&device, units + server, server_end - server);
    put_unit(&device, '\\');
    put_units(&device, units + share, end - share);
    root.volume = node_text_from_units(&device);
    root.end = end + (end < path->len);
  } else if (windows && path->len >= 2 && node_drive_letter(units[0]) &&
             units[1] == ':') {
    root.volume = node_path_slice(path, 0, 2);
    root.absolute = path->len >= 3 && node_path_sep(units[2], true);
    root.end = 2 + root.absolute;
  }
  return root;
}

typedef struct {
  uint32_t start, end;
} tsnode_path_part;

typedef struct {
  tsnode_path_part *entries;
  size_t count, capacity;
} tsnode_path_parts;

static bool node_path_parent_part(const tsstr *path, tsnode_path_part part) {
  return part.end == part.start + 2 && path->units[part.start] == '.' &&
         path->units[part.start + 1] == '.';
}

static tsnode_path_parts node_path_parts(tsstr *path, uint32_t start,
                                         bool windows, bool normalize,
                                         bool absolute) {
  tsnode_path_parts parts = {0};
  while (start < path->len) {
    while (start < path->len && node_path_sep(path->units[start], windows))
      ++start;
    uint32_t end = start;
    while (end < path->len && !node_path_sep(path->units[end], windows))
      ++end;
    if (end == start)
      break;
    tsnode_path_part part = {start, end};
    start = end;
    if (normalize) {
      if (part.end == part.start + 1 && path->units[part.start] == '.')
        continue;
      if (node_path_parent_part(path, part)) {
        if (parts.count &&
            !node_path_parent_part(path, parts.entries[parts.count - 1])) {
          --parts.count;
          continue;
        }
        if (absolute)
          continue;
      }
    }
    if (parts.count == parts.capacity) {
      parts.capacity = parts.capacity ? parts.capacity * 2 : 8;
      parts.entries =
          xrealloc(parts.entries, parts.capacity * sizeof *parts.entries);
    }
    parts.entries[parts.count++] = part;
  }
  return parts;
}

static tsstr *node_path_clean(tsstr *path, tsnode_root root, bool windows,
                              bool preserve_trailing) {
  uint16_t sep = windows ? '\\' : '/';
  tsnode_path_parts parts =
      node_path_parts(path, root.end, windows, true, root.absolute);
  CONSOLE_LINE(output);
  put_str(&output, root.volume);
  if (root.absolute)
    put_unit(&output, sep);
  else if (!parts.count)
    put_unit(&output, '.');
  if (windows && !root.absolute && !root.volume->len && parts.count) {
    tsnode_path_part first = parts.entries[0];
    if (first.end >= first.start + 2 &&
        node_drive_letter(path->units[first.start]) &&
        path->units[first.start + 1] == ':')
      put_cstr(&output, ".\\");
  }
  for (size_t i = 0; i < parts.count; ++i) {
    if (i)
      put_unit(&output, sep);
    tsnode_path_part part = parts.entries[i];
    put_units(&output, path->units + part.start, part.end - part.start);
  }
  if (preserve_trailing && path->len &&
      node_path_sep(path->units[path->len - 1], windows) &&
      (parts.count || !root.absolute))
    put_unit(&output, sep);
  free(parts.entries);
  return node_text_from_units(&output);
}

static bool node_path_string(tsv value, const char *label) {
  if (is_str(value))
    return true;
  char message[100];
  snprintf(message, sizeof message,
           "The \"%s\" argument must be of type string", label);
  node_invalid_type(message, value);
  return false;
}

static tsstr *node_path_workdir(void) {
  size_t size = 256;
  char *path = NULL;
  for (;;) {
    path = xrealloc(path, size);
    if (getcwd(path, size)) {
      tsstr *text = decode_utf8((const uint8_t *)path, strlen(path));
      free(path);
      return text;
    }
    int error = errno;
    if (error != ERANGE) {
      free(path);
      node_errno_exception(error, "uv_cwd", NULL, NULL);
      return NULL;
    }
    size *= 2;
  }
}

static tsstr *node_path_resolution_cwd(void) {
  if (!host_process)
    return node_path_workdir();
  tsv fn = get_property(host_process, ascii("cwd"));
  if (fn == TSV_EXCEPTION)
    return NULL;
  if (!is_function(fn)) {
    type_error("process.cwd is not a function");
    return NULL;
  }
  tsv result = call_js(fn, host_process, NULL, 0);
  return result == TSV_EXCEPTION ? NULL : to_string(result);
}

static tsstr *node_path_fold(tsstr *value) {
  tsv text =
      string_lower(TSV_UNDEFINED, from_str(value), NULL, 0, TSV_UNDEFINED);
  return as_str(text);
}

static bool node_same_volume(tsstr *a, tsstr *b) {
  return str_eq(a, b) || str_eq(node_path_fold(a), node_path_fold(b));
}

static tsv node_path_resolve(const tsv *args, uint64_t count, bool windows) {
  tsstr *volume = empty_string();
  tsstr **segments = xrealloc(NULL, (count + 1) * sizeof *segments);
  size_t used = 0;
  bool absolute = false;
  for (uint64_t i = count + 1; i > 0; --i) {
    if (absolute && (!windows || volume->len))
      break;
    tsstr *path;
    if (i == 1) {
      if (absolute)
        break;
      path = node_path_resolution_cwd();
      if (!path) {
        free(segments);
        return TSV_EXCEPTION;
      }
    } else {
      tsv input = args[i - 2];
      if (!is_str(input)) {
        char name[64];
        snprintf(name, sizeof name, "paths[%" PRIu64 "]", i - 2);
        free(segments);
        node_path_string(input, name);
        return TSV_EXCEPTION;
      }
      path = as_str(input);
      if (!path->len)
        continue;
    }
    tsnode_root root = node_path_root(path, windows);
    if (root.volume->len) {
      if (volume->len && !node_same_volume(volume, root.volume))
        continue;
      if (!volume->len)
        volume = root.volume;
    }
    if (!absolute) {
      segments[used++] = node_path_slice(path, root.end, path->len);
      absolute = root.absolute;
    }
  }

  CONSOLE_LINE(joined);
  for (size_t i = used; i > 0; --i) {
    put_str(&joined, segments[i - 1]);
    if (i > 1)
      put_unit(&joined, '/');
  }
  free(segments);
  tsstr *tail = node_text_from_units(&joined);
  if (!tail)
    return TSV_EXCEPTION;
  tsnode_root root = {.volume = volume, .absolute = absolute};
  return node_string_or_exception(node_path_clean(tail, root, windows, false));
}

static tsv node_path_join(const tsv *args, uint64_t count, bool windows) {
  tsstr *first = NULL;
  CONSOLE_LINE(joined);
  for (uint64_t i = 0; i < count; ++i) {
    if (!node_path_string(args[i], "path")) {
      dispose_line(&joined);
      return TSV_EXCEPTION;
    }
    tsstr *part = as_str(args[i]);
    if (!part->len)
      continue;
    if (first)
      put_unit(&joined, windows ? '\\' : '/');
    else
      first = part;
    put_str(&joined, part);
  }
  tsstr *path = node_text_from_units(&joined);
  if (!path)
    return TSV_EXCEPTION;
  if (windows && first && path->len >= 2 &&
      node_path_sep(path->units[0], true) &&
      node_path_sep(path->units[1], true)) {
    bool unc = first->len > 2 && node_path_sep(first->units[1], true) &&
               !node_path_sep(first->units[2], true);
    if (!unc) {
      uint32_t i = 1;
      while (i + 1 < path->len && node_path_sep(path->units[i + 1], true))
        ++i;
      path = node_path_slice(path, i, path->len);
    }
  }
  return from_str(
      node_path_clean(path, node_path_root(path, windows), windows, true));
}

static tsv node_path_relative(tsv from, tsv to, bool windows) {
  if (!node_path_string(from, "from") || !node_path_string(to, "to"))
    return TSV_EXCEPTION;
  if (strict_eq(from, to))
    return from_str(empty_string());
  tsv a = node_path_resolve(&from, 1, windows);
  if (a == TSV_EXCEPTION)
    return a;
  tsv b = node_path_resolve(&to, 1, windows);
  if (b == TSV_EXCEPTION)
    return b;
  tsstr *left = as_str(a), *right = as_str(b);
  tsnode_root ls = node_path_root(left, windows),
              rs = node_path_root(right, windows);
  if (windows && !node_same_volume(ls.volume, rs.volume))
    return b;
  tsnode_path_parts lp = node_path_parts(left, ls.end, windows, false, true);
  tsnode_path_parts rp = node_path_parts(right, rs.end, windows, false, true);
  size_t equal = 0;
  while (equal < lp.count && equal < rp.count) {
    tsnode_path_part l = lp.entries[equal], r = rp.entries[equal];
    tsstr *lhs = node_path_slice(left, l.start, l.end);
    tsstr *rhs = node_path_slice(right, r.start, r.end);
    if (!(windows ? node_same_volume(lhs, rhs) : str_eq(lhs, rhs)))
      break;
    ++equal;
  }
  CONSOLE_LINE(output);
  uint16_t sep = windows ? '\\' : '/';
  for (size_t i = equal; i < lp.count; ++i) {
    if (output.len)
      put_unit(&output, sep);
    put_cstr(&output, "..");
  }
  for (size_t i = equal; i < rp.count; ++i) {
    if (output.len)
      put_unit(&output, sep);
    tsnode_path_part part = rp.entries[i];
    put_units(&output, right->units + part.start, part.end - part.start);
  }
  free(lp.entries);
  free(rp.entries);
  return node_string_or_exception(node_text_from_units(&output));
}

static tsnode_path_part node_path_tail(tsstr *text, uint32_t floor,
                                       bool windows) {
  uint32_t end = text->len;
  while (end > floor && node_path_sep(text->units[end - 1], windows))
    --end;
  uint32_t start = end;
  while (start > floor && !node_path_sep(text->units[start - 1], windows))
    --start;
  return (tsnode_path_part){start, end};
}

static uint32_t node_path_extension(tsstr *path, tsnode_path_part tail,
                                    bool parent_ext) {
  uint32_t length = tail.end - tail.start;
  if (!length || (!parent_ext && node_path_parent_part(path, tail)))
    return tail.end;
  for (uint32_t i = tail.end - 1; i > tail.start; --i)
    if (path->units[i] == '.')
      return i;
  return tail.end;
}

static uint32_t node_path_drive_floor(const tsstr *path, bool windows) {
  return windows && path->len >= 2 && node_drive_letter(path->units[0]) &&
                 path->units[1] == ':'
             ? 2
             : 0;
}

static tsv node_path_basename(tsv input, tsv value, bool windows) {
  if (value != TSV_UNDEFINED && !node_path_string(value, "suffix"))
    return TSV_EXCEPTION;
  if (!node_path_string(input, "path"))
    return TSV_EXCEPTION;
  tsstr *path = as_str(input);
  uint32_t floor = node_path_drive_floor(path, windows);
  tsnode_path_part tail = node_path_tail(path, floor, windows);
  if (value == TSV_UNDEFINED)
    return from_str(node_path_slice(path, tail.start, tail.end));
  tsstr *suffix = as_str(value);
  if (suffix->len && suffix->len <= path->len) {
    if (str_eq(path, suffix))
      return from_str(empty_string());
    if (tail.end == floor)
      return from_str(node_path_slice(path, floor, path->len));
    if (suffix->len < tail.end - tail.start &&
        !memcmp(path->units + tail.end - suffix->len, suffix->units,
                suffix->len * sizeof(uint16_t)))
      tail.end -= suffix->len;
  }
  return from_str(node_path_slice(path, tail.start, tail.end));
}

static tsv node_path_parse(tsstr *path, bool windows) {
  tsnode_root root = node_path_root(path, windows);
  tsnode_path_part tail = node_path_tail(path, root.end, windows);
  bool parent_ext = !windows && root.end == 1 && tail.start == 1;
  uint32_t extension = node_path_extension(path, tail, parent_ext);
  uint32_t directory = tail.start > root.end ? tail.start - 1 : root.end;
  tsv result = tsllvm_rt_object_new();
  static const char *const names[] = {"root", "dir", "base", "ext", "name"};
  uint32_t starts[] = {0, 0, tail.start, extension, tail.start};
  uint32_t ends[] = {root.end, directory, tail.end, tail.end, extension};
  for (unsigned i = 0; i < 5; ++i)
    define(as_object(result), ascii(names[i]),
           from_str(node_path_slice(path, starts[i], ends[i])), DATA_PROPERTY);
  return result;
}

static tsv node_path_format(tsv input, bool windows) {
  tsv array = is_array_exotic(input, "IsArray");
  if (array == TSV_EXCEPTION)
    return array;
  if (!is_object(input) || is_function(input) || array == TSV_TRUE)
    return node_invalid_type(
        "The \"pathObject\" argument must be of type object", input);
  tsv dir = get_property(input, ascii("dir"));
  if (dir == TSV_EXCEPTION)
    return dir;
  if (!truthy(dir)) {
    dir = get_property(input, ascii("root"));
    if (dir == TSV_EXCEPTION)
      return dir;
  }
  tsv base = get_property(input, ascii("base"));
  if (base == TSV_EXCEPTION)
    return base;
  if (!truthy(base)) {
    tsv name = get_property(input, ascii("name"));
    if (name == TSV_EXCEPTION)
      return name;
    tsv ext = get_property(input, ascii("ext"));
    if (ext == TSV_EXCEPTION)
      return ext;
    if (!truthy(ext)) {
      ext = from_str(empty_string());
    } else {
      tsv first = tsllvm_rt_object_get(ext, from_d(0), NULL);
      if (first == TSV_EXCEPTION)
        return first;
      if (!codec_matches(first, ".")) {
        tsstr *text = to_string(ext);
        if (!text)
          return TSV_EXCEPTION;
        ext = node_string_or_exception(str_concat(ascii("."), text));
        if (ext == TSV_EXCEPTION)
          return ext;
      }
    }
    tsstr *name_text = truthy(name) ? to_string(name) : empty_string();
    tsstr *ext_text = to_string(ext);
    if (!name_text || !ext_text)
      return TSV_EXCEPTION;
    base = node_string_or_exception(str_concat(name_text, ext_text));
    if (base == TSV_EXCEPTION)
      return base;
  }
  if (!truthy(dir))
    return base;
  tsv root = get_property(input, ascii("root"));
  if (root == TSV_EXCEPTION)
    return root;
  tsstr *parent = to_string(dir);
  if (!parent)
    return TSV_EXCEPTION;
  CONSOLE_LINE(output);
  put_str(&output, parent);
  if (!strict_eq(dir, root))
    put_unit(&output, windows ? '\\' : '/');
  tsstr *filename = to_string(base);
  if (!filename) {
    dispose_line(&output);
    return TSV_EXCEPTION;
  }
  put_str(&output, filename);
  return node_string_or_exception(node_text_from_units(&output));
}

static tsv node_path_namespace(tsv input, bool windows) {
  if (!windows || !is_str(input) || !as_str(input)->len)
    return input;
  tsv normalized = node_path_resolve(&input, 1, true);
  if (normalized == TSV_EXCEPTION)
    return normalized;
  tsstr *path = as_str(normalized);
  if (path->len <= 2)
    return input;
  CONSOLE_LINE(output);
  const uint16_t *u = path->units;
  if (u[0] == '\\' && u[1] == '\\') {
    if (u[2] == '?' || u[2] == '.')
      return normalized;
    put_cstr(&output, "\\\\?\\UNC\\");
    put_units(&output, u + 2, path->len - 2);
  } else if (node_drive_letter(u[0]) && u[1] == ':' && u[2] == '\\') {
    put_cstr(&output, "\\\\?\\");
    put_str(&output, path);
  } else {
    return normalized;
  }
  return node_string_or_exception(node_text_from_units(&output));
}

typedef enum {
  PATH_RESOLVE,
  PATH_NORMALIZE,
  PATH_IS_ABSOLUTE,
  PATH_JOIN,
  PATH_RELATIVE,
  PATH_NAMESPACE,
  PATH_DIRNAME,
  PATH_BASENAME,
  PATH_EXTNAME,
  PATH_FORMAT,
  PATH_PARSE
} tsnode_path_op;

static tsv node_path_call(tsnode_path_op op, const tsv *args, uint64_t n,
                          bool windows) {
  tsv first = array_argument(args, n, 0), second = array_argument(args, n, 1);
  switch (op) {
  case PATH_RESOLVE:
    return node_path_resolve(args, n, windows);
  case PATH_JOIN:
    return node_path_join(args, n, windows);
  case PATH_RELATIVE:
    return node_path_relative(first, second, windows);
  case PATH_NAMESPACE:
    return node_path_namespace(first, windows);
  case PATH_BASENAME:
    return node_path_basename(first, second, windows);
  case PATH_FORMAT:
    return node_path_format(first, windows);
  default:
    break;
  }
  if (!node_path_string(first, "path"))
    return TSV_EXCEPTION;
  tsstr *path = as_str(first);
  tsnode_root root = node_path_root(path, windows);
  switch (op) {
  case PATH_NORMALIZE:
    return node_string_or_exception(node_path_clean(path, root, windows, true));
  case PATH_IS_ABSOLUTE:
    return from_bool(root.absolute);
  case PATH_DIRNAME: {
    tsnode_path_part tail = node_path_tail(path, root.end, windows);
    uint32_t end = tail.start > root.end ? tail.start - 1 : root.end;
    if (!windows && root.absolute && tail.start == 2)
      end = 2;
    return from_str(end ? node_path_slice(path, 0, end) : ascii("."));
  }
  case PATH_EXTNAME: {
    tsnode_path_part tail =
        node_path_tail(path, node_path_drive_floor(path, windows), windows);
    return from_str(node_path_slice(
        path, node_path_extension(path, tail, false), tail.end));
  }
  case PATH_PARSE:
    return node_path_parse(path, windows);
  default:
    abort();
  }
}

#define NODE_PATH_CALL(api, name, op, windows)                                 \
  static tsv node_path_##api##_##name(                                         \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args, uint64_t n, NATIVE_NEW_TARGET) {                        \
    return node_path_call(PATH_##op, args, n, windows);                        \
  }
#define NODE_PATH_METHOD(name, op)                                             \
  NODE_PATH_CALL(posix, name, op, false)                                       \
  NODE_PATH_CALL(win32, name, op, true)
NODE_PATH_METHOD(resolve, RESOLVE)
NODE_PATH_METHOD(normalize, NORMALIZE)
NODE_PATH_METHOD(isAbsolute, IS_ABSOLUTE)
NODE_PATH_METHOD(join, JOIN)
NODE_PATH_METHOD(relative, RELATIVE)
NODE_PATH_METHOD(toNamespacedPath, NAMESPACE)
NODE_PATH_METHOD(dirname, DIRNAME)
NODE_PATH_METHOD(basename, BASENAME)
NODE_PATH_METHOD(extname, EXTNAME)
NODE_PATH_METHOD(format, FORMAT)
NODE_PATH_METHOD(parse, PARSE)
#undef NODE_PATH_METHOD
#undef NODE_PATH_CALL
