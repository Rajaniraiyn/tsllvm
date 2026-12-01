// Promise-backed paths keep argument validation on the isolate and publish
// syscall results through the host's completion admission point.
#define NODE_FS_PROMISE(name)                                                  \
  static tsv node_fs_promise_##name(                                           \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t n __attribute__((unused)), NATIVE_NEW_TARGET)

typedef enum {
  FS_PROMISE_ACCESS,
  FS_PROMISE_UNLINK,
  FS_PROMISE_RENAME
} tsfs_promise_op;

typedef struct {
  tsworker_request worker;
  tsv promise;
  char *path, *dest;
  tsfs_promise_op operation;
  int mode, error;
} tsfs_operation;

static void execute_fs_operation(tsworker_request *worker) {
  tsfs_operation *request = (tsfs_operation *)worker;
  int outcome;
  do {
    switch (request->operation) {
    case FS_PROMISE_ACCESS:
      outcome = access(request->path, request->mode);
      break;
    case FS_PROMISE_UNLINK:
      outcome = unlink(request->path);
      break;
    case FS_PROMISE_RENAME:
      outcome = rename(request->path, request->dest);
      break;
    }
  } while (outcome < 0 && errno == EINTR);
  request->error = outcome < 0 ? errno : 0;
}

static void complete_fs_operation(tsjob *job) {
  tsfs_operation *request = (tsfs_operation *)job;
  tsv result = TSV_UNDEFINED;
  if (request->error) {
    static const char *const call[] = {"access", "unlink", "rename"};
    node_errno_exception(request->error, call[request->operation],
                         request->path, request->dest);
    result = tsllvm_rt_take_exception();
  }
  settle(as_promise(request->promise), request->error != 0, result);
  free(request->path);
  free(request->dest);
  free(request);
}

static tsv submit_fs_operation(tsfs_promise_op operation, const tsv *args,
                               uint64_t count) {
  activate_dynamic_dispatcher();
  init_promise();
  tspromise *promise = new_promise(promise_prototype);
  tsv input = array_argument(args, count, 0);
  bool rename = operation == FS_PROMISE_RENAME;
  char *path = node_fs_path(input, rename ? "oldPath" : "path");
  char *dest = NULL;
  int mode = F_OK;
  if (!path)
    goto rejected;
  if (rename) {
    dest = node_fs_path(array_argument(args, count, 1), "newPath");
    if (!dest)
      goto rejected;
  }
  if (operation == FS_PROMISE_ACCESS &&
      !node_fs_access_mode(array_argument(args, count, 1), &mode))
    goto rejected;

  tsfs_operation *request = xrealloc(NULL, sizeof *request);
  *request = (tsfs_operation){
      .worker = {.completion.run = complete_fs_operation,
                 .execute = execute_fs_operation},
      .promise = boxed_object(promise),
      .path = path,
      .dest = dest,
      .operation = operation,
      .mode = mode,
  };
  int submission_error = host_submit(&request->worker, &request->promise, 1);
  if (submission_error) {
    request->error = submission_error;
    request->worker.completion.realm = active_realm;
    complete_fs_operation(&request->worker.completion);
  }
  return boxed_object(promise);

rejected:
  free(path);
  free(dest);
  settle(promise, true, tsllvm_rt_take_exception());
  return boxed_object(promise);
}

NODE_FS_PROMISE(access) {
  return submit_fs_operation(FS_PROMISE_ACCESS, args, n);
}
NODE_FS_PROMISE(unlink) {
  return submit_fs_operation(FS_PROMISE_UNLINK, args, n);
}
NODE_FS_PROMISE(rename) {
  return submit_fs_operation(FS_PROMISE_RENAME, args, n);
}

#include "tsllvm_node_fs_async_files.c"

#undef NODE_FS_PROMISE
