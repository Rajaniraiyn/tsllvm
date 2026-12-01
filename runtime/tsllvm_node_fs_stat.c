// Synchronous file metadata. Time objects are materialized on access.
enum { FS_ATIME, FS_MTIME, FS_CTIME, FS_BTIME, FS_DATE_COUNT };
enum {
  FS_DEV,
  FS_MODE,
  FS_NLINK,
  FS_UID,
  FS_GID,
  FS_RDEV,
  FS_BLKSIZE,
  FS_INO,
  FS_SIZE,
  FS_BLOCKS,
  FS_FIELD_COUNT
};

static const char *const node_stat_fields[] = {
    "dev",  "mode",    "nlink", "uid",  "gid",
    "rdev", "blksize", "ino",   "size", "blocks"};
static const char *const node_stat_ms[] = {"atimeMs", "mtimeMs", "ctimeMs",
                                           "birthtimeMs"};
static const char *const node_stat_ns[] = {"atimeNs", "mtimeNs", "ctimeNs",
                                           "birthtimeNs"};
static const char *const node_stat_date[] = {"atime", "mtime", "ctime",
                                             "birthtime"};

typedef struct {
  uint64_t fields[FS_FIELD_COUNT];
  struct timespec time[FS_DATE_COUNT];
} tsnode_stat;

static tsv node_stat_proto[2];
static tsstr *node_stat_dates[FS_DATE_COUNT];

static tsv node_stat_get_date(tsv receiver, unsigned field) {
  tsv cached =
      tsllvm_rt_object_get(receiver, from_key(node_stat_dates[field]), NULL);
  if (cached != TSV_UNDEFINED)
    return cached;
  tsv ms = tsllvm_rt_object_get(receiver, from_str(ascii(node_stat_ms[field])),
                                NULL);
  if (ms == TSV_EXCEPTION)
    return ms;
  tsv numeric =
      number_call(builtin_Number, TSV_UNDEFINED, &ms, 1, TSV_UNDEFINED);
  if (numeric == TSV_EXCEPTION)
    return numeric;
  double value = to_d(numeric);
  if (isfinite(value) && value - floor(value) >= 0.5)
    value = ceil(value);
  else if (isfinite(value))
    value = floor(value);
  numeric = from_d(value);
  tsv date =
      date_construct(builtin_Date, TSV_UNDEFINED, &numeric, 1, builtin_Date);
  if (date == TSV_EXCEPTION)
    return date;
  return tsllvm_rt_object_set(receiver, from_key(node_stat_dates[field]), date,
                              true);
}

#define NODE_STAT_DATE(name, index)                                            \
  NODE_FS_NATIVE(stat_get_##name) {                                            \
    return node_stat_get_date(receiver, index);                                \
  }                                                                            \
  NODE_FS_NATIVE(stat_set_##name) {                                            \
    tsv value = array_argument(args, n, 0);                                    \
    tsv result = tsllvm_rt_object_set(                                         \
        receiver, from_key(node_stat_dates[index]), value, true);              \
    return result == TSV_EXCEPTION ? result : TSV_UNDEFINED;                   \
  }
NODE_STAT_DATE(atime, FS_ATIME)
NODE_STAT_DATE(mtime, FS_MTIME)
NODE_STAT_DATE(ctime, FS_CTIME)
NODE_STAT_DATE(birthtime, FS_BTIME)
#undef NODE_STAT_DATE

NODE_FS_NATIVE(stat_mode) {
  tsv mode = tsllvm_rt_object_get(receiver, from_str(ascii("mode")), NULL);
  tsv mask = array_argument(args, n, 0);
  if (mode == TSV_EXCEPTION)
    return mode;
  double mode_number, mask_number;
  if (is_bigint(mode)) {
    if (!numeric_value(mask, &mask_number))
      return TSV_EXCEPTION;
    return from_bool((binary_encode_bigint(mode) & S_IFMT) ==
                     (uint64_t)to_int32(mask_number));
  }
  if (!numeric_value(mode, &mode_number))
    return TSV_EXCEPTION;
  return from_bool(strict_eq(from_d(to_int32(mode_number) & S_IFMT), mask));
}

#define NODE_STAT_TEST(name, mask)                                             \
  NODE_FS_NATIVE(stat_##name) {                                                \
    tsv method = tsllvm_rt_object_get(                                         \
        receiver, from_str(ascii("_checkModeProperty")), NULL);                \
    if (method == TSV_EXCEPTION)                                               \
      return method;                                                           \
    if (!is_function(method))                                                  \
      return type_error("this._checkModeProperty is not a function");          \
    tsv type = from_d(mask);                                                   \
    return call_js(method, receiver, &type, 1);                                \
  }
NODE_STAT_TEST(isDirectory, S_IFDIR)
NODE_STAT_TEST(isFile, S_IFREG)
NODE_STAT_TEST(isBlockDevice, S_IFBLK)
NODE_STAT_TEST(isCharacterDevice, S_IFCHR)
NODE_STAT_TEST(isSymbolicLink, S_IFLNK)
NODE_STAT_TEST(isFIFO, S_IFIFO)
NODE_STAT_TEST(isSocket, S_IFSOCK)
#undef NODE_STAT_TEST

static void node_stat_init(void) {
  if (node_stat_proto[0])
    return;
  tsv base = object_new(object_prototype, TSV_HEAP_OBJECT);
#define NODE_STAT_METHOD(name)                                                 \
  define(as_object(base), ascii(#name), native(node_fs_stat_##name, "", 0),    \
         DATA_PROPERTY);
  NODE_STAT_METHOD(isDirectory)
  NODE_STAT_METHOD(isFile)
  NODE_STAT_METHOD(isBlockDevice)
  NODE_STAT_METHOD(isCharacterDevice)
  NODE_STAT_METHOD(isSymbolicLink)
  NODE_STAT_METHOD(isFIFO)
  NODE_STAT_METHOD(isSocket)
#undef NODE_STAT_METHOD
  for (unsigned i = 0; i < FS_DATE_COUNT; ++i)
    node_stat_dates[i] = new_symbol(ascii(node_stat_date[i]));
  static const tscode gets[] = {node_fs_stat_get_atime, node_fs_stat_get_mtime,
                                node_fs_stat_get_ctime,
                                node_fs_stat_get_birthtime};
  static const tscode sets[] = {node_fs_stat_set_atime, node_fs_stat_set_mtime,
                                node_fs_stat_set_ctime,
                                node_fs_stat_set_birthtime};
  for (unsigned i = 0; i < 2; ++i) {
    tsv prototype = object_new(base, TSV_HEAP_OBJECT);
    node_stat_proto[i] = prototype;
    for (unsigned t = 0; t < FS_DATE_COUNT; ++t) {
      tsaccessor *entry = heap_alloc_layout(sizeof *entry, HEAP_ACCESSOR);
      *entry =
          (tsaccessor){native(gets[t], "get", 0), native(sets[t], "set", 1)};
      define(as_object(prototype), ascii(node_stat_date[t]), (uintptr_t)entry,
             ACCESSOR | CONFIGURABLE | ENUMERABLE);
    }
    define(as_object(prototype), ascii("_checkModeProperty"),
           native(node_fs_stat_mode, "", 1), DATA_PROPERTY);
  }
}

static tsv node_stat_box(const tsnode_stat *info, bool big) {
  node_stat_init();
  tsv result = object_new(node_stat_proto[big], TSV_HEAP_OBJECT);
  tsobject *object = as_object(result);
  for (unsigned field = 0; field < FS_FIELD_COUNT; ++field) {
    tsv value = big ? big_from_u64(info->fields[field])
                    : from_d((double)info->fields[field]);
    define(object, ascii(node_stat_fields[field]), value, DATA_PROPERTY);
  }
  tsv nanoseconds[FS_DATE_COUNT];
  for (unsigned i = 0; i < FS_DATE_COUNT; ++i) {
    const struct timespec *time = &info->time[i];
    tsv milliseconds;
    if (big) {
      tsv secs = big_from_i64(time->tv_sec);
      tsv nanos = bigint_immediate(time->tv_nsec);
      nanoseconds[i] = bigint_binary(
          BIG_add, bigint_binary(BIG_mul, secs, bigint_immediate(1000000000)),
          nanos);
      milliseconds =
          bigint_binary(BIG_div, nanoseconds[i], bigint_immediate(1000000));
    } else {
      milliseconds =
          from_d((double)time->tv_sec * 1000.0 + time->tv_nsec / 1000000.0);
    }
    define(object, ascii(node_stat_ms[i]), milliseconds, DATA_PROPERTY);
  }
  if (big)
    for (unsigned i = 0; i < FS_DATE_COUNT; ++i)
      define(object, ascii(node_stat_ns[i]), nanoseconds[i], DATA_PROPERTY);
  return result;
}

static int node_stat_at(int dir, const char *path, int flags, bool descriptor,
                        tsnode_stat *out) {
#ifdef SYS_statx
  struct statx statx_info;
  int statx_flags = descriptor ? 0x1000 /* AT_EMPTY_PATH */ : flags;
  if (syscall(SYS_statx, dir, path, statx_flags,
              STATX_BASIC_STATS | STATX_BTIME, &statx_info) == 0) {
    const struct statx *s = &statx_info;
    *out = (tsnode_stat){
        .fields = {makedev(s->stx_dev_major, s->stx_dev_minor), s->stx_mode,
                   s->stx_nlink, s->stx_uid, s->stx_gid,
                   makedev(s->stx_rdev_major, s->stx_rdev_minor),
                   s->stx_blksize, s->stx_ino, s->stx_size, s->stx_blocks},
        .time = {{s->stx_atime.tv_sec, s->stx_atime.tv_nsec},
                 {s->stx_mtime.tv_sec, s->stx_mtime.tv_nsec},
                 {s->stx_ctime.tv_sec, s->stx_ctime.tv_nsec},
                 {(s->stx_mask & STATX_BTIME) ? s->stx_btime.tv_sec : 0,
                  (s->stx_mask & STATX_BTIME) ? s->stx_btime.tv_nsec : 0}},
    };
    return 0;
  }
  if (errno != ENOSYS && errno != EPERM)
    return errno;
#endif
  struct stat info;
  int status =
      descriptor ? fstat(dir, &info) : fstatat(dir, path, &info, flags);
  if (status < 0)
    return errno;
  *out = (tsnode_stat){
      .fields = {info.st_dev, info.st_mode, info.st_nlink, info.st_uid,
                 info.st_gid, info.st_rdev, info.st_blksize, info.st_ino,
                 info.st_size, info.st_blocks},
      .time = {info.st_atim, info.st_mtim, info.st_ctim, {0, 0}},
  };
  return 0;
}

static tsv node_stat_sync(tsv source, tsv options, const char *call, int flags,
                          bool descriptor) {
  uint64_t fd = 0;
  char *path = NULL;
  if (descriptor) {
    if (!node_buffer_range_arg(source, "fd", INT32_MAX, &fd))
      return TSV_EXCEPTION;
  } else {
    path = node_fs_path(source, "path");
    if (!path)
      return TSV_EXCEPTION;
  }
  tsv big =
      options == TSV_UNDEFINED
          ? TSV_FALSE
          : tsllvm_rt_object_get(options, from_str(ascii("bigint")), NULL);
  tsv throw_if_missing = TSV_TRUE;
  if (big != TSV_EXCEPTION && !descriptor && options != TSV_UNDEFINED)
    throw_if_missing =
        tsllvm_rt_object_get(options, from_str(ascii("throwIfNoEntry")), NULL);
  tsv result = TSV_EXCEPTION;
  if (big != TSV_EXCEPTION && throw_if_missing != TSV_EXCEPTION) {
    tsnode_stat info;
    int error = node_stat_at(descriptor ? (int)fd : AT_FDCWD, path ? path : "",
                             flags, descriptor, &info);
    if (!error)
      result = node_stat_box(&info, big == TSV_TRUE);
    else if (error == ENOENT && throw_if_missing == TSV_FALSE)
      result = TSV_UNDEFINED;
    else
      result = node_fs_system_error(error, call, path, NULL);
  }
  free(path);
  return result;
}

NODE_FS_NATIVE(statSync) {
  return node_stat_sync(array_argument(args, n, 0), array_argument(args, n, 1),
                        "stat", 0, false);
}

NODE_FS_NATIVE(lstatSync) {
  return node_stat_sync(array_argument(args, n, 0), array_argument(args, n, 1),
                        "lstat", AT_SYMLINK_NOFOLLOW, false);
}

NODE_FS_NATIVE(fstatSync) {
  return node_stat_sync(array_argument(args, n, 0), array_argument(args, n, 1),
                        "fstat", 0, true);
}
