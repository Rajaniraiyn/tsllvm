// Directory iteration uses the native filesystem, sorting entry names before
// publishing them and retaining breadth-first traversal for recursive scans.

static char *node_fs_join(const char *path, const char *name) {
  size_t left = strlen(path), right = strlen(name);
  bool slash = left && path[left - 1] != '/';
  char *joined = xrealloc(NULL, left + slash + right + 1);
  memcpy(joined, path, left);
  if (slash)
    joined[left++] = '/';
  memcpy(joined + left, name, right + 1);
  return joined;
}

static void node_fs_parent(char *path) {
  size_t end = strlen(path);
  while (end > 1 && path[end - 1] == '/')
    --end;
  while (end && path[end - 1] != '/')
    --end;
  while (end > 1 && path[end - 1] == '/')
    --end;
  path[end] = '\0';
}

static int node_fs_mkdir_recursive(const char *path, mode_t mode,
                                   tsstr **first) {
  if (mkdir(path, mode) == 0) {
    if (!*first)
      *first = decode_utf8((const uint8_t *)path, strlen(path));
    return 0;
  }
  int error = errno;
  if (error == ENOENT) {
    size_t size = strlen(path) + 1;
    char *parent = xrealloc(NULL, size);
    memcpy(parent, path, size);
    node_fs_parent(parent);
    if (*parent && strcmp(path, parent) != 0) {
      error = node_fs_mkdir_recursive(parent, mode, first);
      if (!error) {
        if (mkdir(path, mode) == 0) {
          free(parent);
          return 0;
        }
        error = errno;
      }
    }
    free(parent);
  }
  if (error == EEXIST) {
    struct stat info;
    if (stat(path, &info) == 0 && S_ISDIR(info.st_mode))
      return 0;
  }
  return error;
}

static bool node_fs_boolean(tsv value, const char *name) {
  if (value == TSV_TRUE || value == TSV_FALSE)
    return true;
  char expected[128];
  snprintf(expected, sizeof expected,
           "The \"%s\" property must be of type boolean", name);
  node_invalid_type(expected, value);
  return false;
}

NODE_FS_NATIVE(mkdirSync) {
  tsv options = array_argument(args, n, 1);
  tsv mode_arg = TSV_UNDEFINED;
  bool recursive = false;
  const char *label = "mode";
  if (is_num(options) || is_str(options)) {
    mode_arg = options;
  } else if (is_object(options)) {
    tsv flag = get_property(options, ascii("recursive"));
    if (flag == TSV_EXCEPTION ||
        (flag != TSV_UNDEFINED && !node_fs_boolean(flag, "options.recursive")))
      return TSV_EXCEPTION;
    recursive = flag == TSV_TRUE;
    mode_arg = get_property(options, ascii("mode"));
    if (mode_arg == TSV_EXCEPTION)
      return mode_arg;
    label = "options.mode";
  }
  mode_t mode;
  if (!node_fs_mode(mode_arg, label, 0777, &mode))
    return TSV_EXCEPTION;
  char *path = node_fs_path(array_argument(args, n, 0), "path");
  if (!path)
    return TSV_EXCEPTION;
  tsstr *first = NULL;
  int error = recursive ? node_fs_mkdir_recursive(path, mode, &first)
              : mkdir(path, mode) == 0 ? 0
                                       : errno;
  tsv outcome = error   ? node_fs_system_error(error, "mkdir", path, NULL)
                : first ? from_str(first)
                        : TSV_UNDEFINED;
  free(path);
  return outcome;
}

NODE_FS_NATIVE(rmdirSync) {
  char *path = node_fs_path(array_argument(args, n, 0), "path");
  if (!path)
    return TSV_EXCEPTION;
  tsv outcome = rmdir(path) < 0
                    ? node_fs_system_error(errno, "rmdir", path, NULL)
                    : TSV_UNDEFINED;
  free(path);
  return outcome;
}

static int node_fs_remove_at(int parent, const char *name, bool recursive) {
  struct stat info;
  if (fstatat(parent, name, &info, AT_SYMLINK_NOFOLLOW) < 0)
    return errno;
  if (!S_ISDIR(info.st_mode))
    return unlinkat(parent, name, 0) < 0 ? errno : 0;
  if (!recursive)
    return EISDIR;
  int fd =
      openat(parent, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return errno;
  DIR *children = fdopendir(fd);
  if (!children) {
    int error = errno;
    close(fd);
    return error;
  }
  int error = 0;
  for (;;) {
    errno = 0;
    struct dirent *entry = readdir(children);
    if (!entry) {
      error = errno;
      break;
    }
    const char *child = entry->d_name;
    if (strcmp(child, ".") == 0 || strcmp(child, "..") == 0)
      continue;
    error = node_fs_remove_at(fd, child, true);
    if (error && error != ENOENT)
      break;
  }
  closedir(children);
  if (!error && unlinkat(parent, name, AT_REMOVEDIR) < 0)
    error = errno;
  return error;
}

static tsv node_fs_rm_directory_error(const char *path) {
  tsv fields = tsllvm_rt_object_new();
  tsv ecode = from_str(ascii("EISDIR")), syscall = from_str(ascii("rm"));
  tsv input = from_str(decode_utf8((const uint8_t *)path, strlen(path)));
  define(as_object(fields), ascii("code"), ecode, DATA_PROPERTY);
  define(as_object(fields), ascii("message"), from_str(ascii("is a directory")),
         DATA_PROPERTY);
  define(as_object(fields), ascii("path"), input, DATA_PROPERTY);
  define(as_object(fields), ascii("syscall"), syscall, DATA_PROPERTY);
  define(as_object(fields), ascii("errno"), from_d(EISDIR), DATA_PROPERTY);
  CONSOLE_LINE(message);
  put_cstr(&message,
           "Path is a directory: rm returned EISDIR (is a directory) ");
  put_str(&message, as_str(input));
  node_error("Error", "ERR_FS_EISDIR", &message);
  dispose_line(&message);
  tsv reason = tsllvm_rt_take_exception();
  tsobject *error = as_object(reason);
  define(error, key_name(), from_str(ascii("SystemError")),
         WRITABLE | CONFIGURABLE);
  define(error, ascii("info"), fields, DATA_PROPERTY);
  define(error, ascii("errno"), from_d(EISDIR), DATA_PROPERTY);
  define(error, ascii("syscall"), syscall, DATA_PROPERTY);
  define(error, ascii("path"), input, DATA_PROPERTY);
  tsllvm_rt_raise(reason);
  return TSV_EXCEPTION;
}

NODE_FS_NATIVE(rmSync) {
  tsv options = array_argument(args, n, 1);
  tsv target = array_argument(args, n, 0);
  bool recursive = false, force = false;
  uint64_t retries = 0, delay = 100;
  if (!nullish(options)) {
    if (!is_object(options) || is_function(options))
      return node_invalid_type(
          "The \"options\" argument must be of type object", options);
    tsv value = get_property(options, ascii("force"));
    if (value == TSV_EXCEPTION ||
        (value != TSV_UNDEFINED && !node_fs_boolean(value, "options.force")))
      return TSV_EXCEPTION;
    force = value == TSV_TRUE;
    value = get_property(options, ascii("recursive"));
    if (value == TSV_EXCEPTION ||
        (value != TSV_UNDEFINED &&
         !node_fs_boolean(value, "options.recursive")))
      return TSV_EXCEPTION;
    recursive = value == TSV_TRUE;
    value = get_property(options, ascii("maxRetries"));
    if (value == TSV_EXCEPTION ||
        (value != TSV_UNDEFINED &&
         !node_buffer_range_arg(value, "options.maxRetries", UINT32_MAX,
                                &retries)))
      return TSV_EXCEPTION;
    value = get_property(options, ascii("retryDelay"));
    if (value == TSV_EXCEPTION ||
        (value != TSV_UNDEFINED &&
         !node_buffer_range_arg(value, "options.retryDelay", UINT32_MAX,
                                &delay)))
      return TSV_EXCEPTION;
  }

  char *path = node_fs_path(target, "path");
  if (!path)
    return TSV_EXCEPTION;
  int error = node_fs_remove_at(AT_FDCWD, path, recursive);
  for (uint64_t attempt = 1; recursive && attempt <= retries; ++attempt) {
    if (error != EBUSY && error != EMFILE && error != ENFILE &&
        error != ENOTEMPTY && error != EPERM)
      break;
    uint64_t pause = delay * attempt;
    struct timespec timeout = {.tv_sec = pause / 1000,
                               .tv_nsec = (pause % 1000) * 1000000};
    while (nanosleep(&timeout, &timeout) < 0 && errno == EINTR) {
    }
    error = node_fs_remove_at(AT_FDCWD, path, true);
  }
  tsv result = TSV_UNDEFINED;
  if (error == EISDIR && !recursive)
    result = node_fs_rm_directory_error(path);
  else if (error && !(force && error == ENOENT))
    result = node_fs_system_error(error, error == ENOENT ? "lstat" : "rm", path,
                                  NULL);
  free(path);
  return result;
}

static tsv node_dirent_proto, node_dirent_ctor;
static tsstr *node_dirent_type;

static tsv make_node_dirent(tsv name, tsv type, tsv parent, tsv prototype) {
  tsv value = object_new(prototype, TSV_HEAP_OBJECT);
  define(as_object(value), ascii("name"), name, DATA_PROPERTY);
  define(as_object(value), ascii("parentPath"), parent, DATA_PROPERTY);
  define(as_object(value), node_dirent_type, type, DATA_PROPERTY);
  return value;
}

NODE_FS_NATIVE(dirent_construct) {
  tsv prototype = get_property(new_target, key_prototype());
  if (prototype == TSV_EXCEPTION)
    return prototype;
  if (!is_object(prototype))
    prototype = node_dirent_proto;
  return make_node_dirent(array_argument(args, n, 0),
                          array_argument(args, n, 1),
                          array_argument(args, n, 2), prototype);
}

NODE_FS_NATIVE(dirent_call) {
  return type_error("Class constructor Dirent cannot be invoked without 'new'");
}

enum {
  NODE_DIR_FILE = 1,
  NODE_DIR_DIRECTORY,
  NODE_DIR_LINK,
  NODE_DIR_FIFO,
  NODE_DIR_SOCKET,
  NODE_DIR_CHARACTER,
  NODE_DIR_BLOCK
};

#define DIRENT_TEST(name, kind)                                                \
  NODE_FS_NATIVE(name) {                                                       \
    tsv type =                                                                 \
        tsllvm_rt_object_get(receiver, from_key(node_dirent_type), NULL);      \
    return type == TSV_EXCEPTION                                               \
               ? type                                                          \
               : from_bool(is_num(type) && to_d(type) == kind);                \
  }
DIRENT_TEST(dirent_file, NODE_DIR_FILE)
DIRENT_TEST(dirent_directory, NODE_DIR_DIRECTORY)
DIRENT_TEST(dirent_link, NODE_DIR_LINK)
DIRENT_TEST(dirent_fifo, NODE_DIR_FIFO)
DIRENT_TEST(dirent_socket, NODE_DIR_SOCKET)
DIRENT_TEST(dirent_character, NODE_DIR_CHARACTER)
DIRENT_TEST(dirent_block, NODE_DIR_BLOCK)
#undef DIRENT_TEST

static tsv node_fs_dirent_constructor(void) {
  if (!node_dirent_ctor) {
    node_dirent_type = new_symbol(ascii("type"));
    node_dirent_proto = object_new(object_prototype, TSV_HEAP_OBJECT);
    node_dirent_ctor =
        builtin_constructor(node_fs_dirent_call, node_fs_dirent_construct,
                            "Dirent", 3, node_dirent_proto);
    install_builtin_method(node_dirent_proto, "isDirectory",
                           node_fs_dirent_directory, 0);
    install_builtin_method(node_dirent_proto, "isFile", node_fs_dirent_file, 0);
    install_builtin_method(node_dirent_proto, "isBlockDevice",
                           node_fs_dirent_block, 0);
    install_builtin_method(node_dirent_proto, "isCharacterDevice",
                           node_fs_dirent_character, 0);
    install_builtin_method(node_dirent_proto, "isSymbolicLink",
                           node_fs_dirent_link, 0);
    install_builtin_method(node_dirent_proto, "isFIFO", node_fs_dirent_fifo, 0);
    install_builtin_method(node_dirent_proto, "isSocket", node_fs_dirent_socket,
                           0);
  }
  return node_dirent_ctor;
}

static int node_fs_dirent_kind(unsigned char type) {
  switch (type) {
  case DT_REG:
    return NODE_DIR_FILE;
  case DT_DIR:
    return NODE_DIR_DIRECTORY;
  case DT_LNK:
    return NODE_DIR_LINK;
  case DT_FIFO:
    return NODE_DIR_FIFO;
  case DT_SOCK:
    return NODE_DIR_SOCKET;
  case DT_CHR:
    return NODE_DIR_CHARACTER;
  case DT_BLK:
    return NODE_DIR_BLOCK;
  default:
    return 0;
  }
}

static tsv node_fs_encode_name(const char *name, tsv encoding) {
  size_t length = strlen(name);
  if (codec_matches(encoding, "buffer")) {
    tsv result = node_buffer_allocated(length, true);
    if (result != TSV_EXCEPTION && length)
      memcpy(typed_array_address(node_uint8_view(result), 0), name, length);
    return result;
  }
  tsnode_encoding enc = node_buffer_encoding(encoding);
  return node_buffer_decode((const uint8_t *)name, length,
                            enc ? enc : NODE_ENCODING_UTF8);
}

static int node_fs_order_names(const struct dirent **first,
                               const struct dirent **second) {
  return strcmp((*first)->d_name, (*second)->d_name);
}

typedef struct node_fs_directory {
  char *relative;
  struct node_fs_directory *next;
} tsnode_directory;

NODE_FS_NATIVE(readdirSync) {
  tsv options_arg = array_argument(args, n, 1);
  tsv encoding;
  if (!node_fs_encoding_option(options_arg, NULL, &encoding))
    return TSV_EXCEPTION;
  tsv root_value = array_argument(args, n, 0);
  char *root = node_fs_path(root_value, "path");
  if (!root)
    return TSV_EXCEPTION;

  tsv output = TSV_EXCEPTION;
  bool recursive = false, dirents = false;
  if (is_object(options_arg) && !is_function(options_arg)) {
    tsv requested = get_property(options_arg, ascii("recursive"));
    if (requested == TSV_EXCEPTION ||
        (!nullish(requested) &&
         !node_fs_boolean(requested, "options.recursive")))
      goto done;
    recursive = requested == TSV_TRUE;
    tsv typed = get_property(options_arg, ascii("withFileTypes"));
    if (typed == TSV_EXCEPTION)
      goto done;
    dirents = truthy(typed);
  }
  if (dirents)
    node_fs_dirent_constructor();
  output = tsllvm_rt_array_new();
  tsnode_directory initial = {.relative = ""};
  tsnode_directory *directory = &initial, *tail = &initial;
  while (directory) {
    const char *relative = directory->relative;
    char *path = *relative ? node_fs_join(root, relative) : NULL;
    const char *full = path ? path : root;
    tsv parent = root_value;
    if (path) {
      const char *normalized =
          path[0] == '.' && path[1] == '/' ? path + 2 : path;
      parent = from_str(
          decode_utf8((const uint8_t *)normalized, strlen(normalized)));
    }
    struct dirent **entries;
    int count = scandir(full, &entries, NULL, node_fs_order_names);
    if (count < 0)
      output = node_fs_system_error(errno, "scandir", full, NULL);
    for (int i = 0; i < count; ++i) {
      struct dirent *entry = entries[i];
      const char *name = entry->d_name;
      if (output != TSV_EXCEPTION && strcmp(name, ".") != 0 &&
          strcmp(name, "..") != 0) {
        int kind = node_fs_dirent_kind(entry->d_type);
        char *child = node_fs_join(relative, name);
        tsv result = node_fs_encode_name(dirents ? name : child, encoding);
        if (result != TSV_EXCEPTION && dirents)
          result =
              make_node_dirent(result, from_d(kind), parent, node_dirent_proto);
        if (result == TSV_EXCEPTION)
          output = result;
        else
          tsllvm_rt_array_append(output, result);
        if (recursive && kind == NODE_DIR_DIRECTORY &&
            output != TSV_EXCEPTION) {
          tsnode_directory *next = xrealloc(NULL, sizeof *next);
          *next = (tsnode_directory){.relative = child};
          tail->next = next;
          tail = next;
        } else {
          free(child);
        }
      }
      free(entry);
    }
    if (count >= 0)
      free(entries);
    free(path);
    tsnode_directory *next = directory->next;
    if (directory != &initial) {
      free(directory->relative);
      free(directory);
    }
    directory = next;
    if (output == TSV_EXCEPTION) {
      while (directory) {
        next = directory->next;
        free(directory->relative);
        free(directory);
        directory = next;
      }
    }
  }
done:
  free(root);
  return output;
}
