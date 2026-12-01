// The isolate converts arguments and presents results. Workers only execute
// the selected operation over owned native arguments and return errno.
typedef struct {
  char *path, *dest;
  int mode;
} tsfs_path_args;

typedef enum {
  FS_PATH_ACCESS,
  FS_PATH_UNLINK,
  FS_PATH_RENAME,
} tsfs_path_op;

typedef struct {
  const char *call;
  const char *path_name;
  const char *dest_name;
  bool takes_mode;
  int (*execute)(const tsfs_path_args *);
} tsfs_path_descriptor;

static int fs_path_access(const tsfs_path_args *args) {
  return access(args->path, args->mode);
}

static int fs_path_unlink(const tsfs_path_args *args) {
  return unlink(args->path);
}

static int fs_path_rename(const tsfs_path_args *args) {
  return rename(args->path, args->dest);
}

static const tsfs_path_descriptor fs_path_operations[] = {
    [FS_PATH_ACCESS] = {"access", "path", NULL, true, fs_path_access},
    [FS_PATH_UNLINK] = {"unlink", "path", NULL, false, fs_path_unlink},
    [FS_PATH_RENAME] = {"rename", "oldPath", "newPath", false, fs_path_rename},
};

RT_INLINE bool fs_path_arguments(const tsfs_path_descriptor *operation,
                                 const tsv *args, uint64_t count,
                                 tsfs_path_args *native) {
  *native = (tsfs_path_args){.mode = F_OK};
  native->path =
      node_fs_path(array_argument(args, count, 0), operation->path_name);
  if (!native->path)
    return false;

  bool valid = true;
  if (operation->dest_name) {
    native->dest =
        node_fs_path(array_argument(args, count, 1), operation->dest_name);
    valid = native->dest != NULL;
  } else if (operation->takes_mode) {
    valid = node_fs_access_mode(array_argument(args, count, 1), &native->mode);
  }
  if (!valid)
    free(native->path);
  return valid;
}

static int fs_path_execute(const tsfs_path_descriptor *operation,
                           const tsfs_path_args *args) {
  return operation->execute(args) < 0 ? errno : 0;
}

static tsv fs_path_result(const tsfs_path_descriptor *operation,
                          const tsfs_path_args *args, int error) {
  return error ? node_errno_exception(error, operation->call, args->path,
                                      args->dest)
               : TSV_UNDEFINED;
}

static void fs_path_dispose(const tsfs_path_args *args) {
  free(args->path);
  free(args->dest);
}

RT_INLINE tsv fs_path_sync(tsfs_path_op op, const tsv *args, uint64_t count) {
  const tsfs_path_descriptor *operation = &fs_path_operations[op];
  tsfs_path_args native;
  if (!fs_path_arguments(operation, args, count, &native))
    return TSV_EXCEPTION;
  tsv result =
      fs_path_result(operation, &native, fs_path_execute(operation, &native));
  fs_path_dispose(&native);
  return result;
}
