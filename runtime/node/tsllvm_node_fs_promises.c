// Promise-backed paths keep argument validation on the isolate and publish
// syscall results through the host's completion admission point.
#define NODE_FS_PROMISE(name)                                                  \
  static tsv node_fs_promise_##name(                                           \
      tsv self __attribute__((unused)), tsv receiver __attribute__((unused)),  \
      const tsv *args __attribute__((unused)),                                 \
      uint64_t n __attribute__((unused)), NATIVE_NEW_TARGET)

typedef struct {
  tsworker_request worker;
  tsv promise;
  tsfs_path_args args;
  tsfs_path_op op;
  int error;
  bool ring;
} tsfs_operation;

static void execute_fs_operation(tsworker_request *worker) {
  tsfs_operation *request = (tsfs_operation *)worker;
  const tsfs_path_descriptor *operation = &fs_path_operations[request->op];
  do {
    request->error = fs_path_execute(operation, &request->args);
  } while (request->error == EINTR);
}

static void complete_fs_operation(tsjob *job) {
  tsfs_operation *request = (tsfs_operation *)job;
  if (request->ring && (request->error == EOPNOTSUPP ||
                        request->error == ENOSYS || request->error == EINTR)) {
    request->ring = false;
    int error = host_submit(&request->worker, &request->promise, 1);
    if (!error)
      return;
    request->error = error;
  }
  const tsfs_path_descriptor *operation = &fs_path_operations[request->op];
  tsv result = fs_path_result(operation, &request->args, request->error);
  if (result == TSV_EXCEPTION)
    result = tsllvm_rt_take_exception();
  settle(as_promise(request->promise), request->error != 0, result);
  fs_path_dispose(&request->args);
  free(request);
}

static tsv submit_fs_operation(tsfs_path_op op, const tsv *args,
                               uint64_t count) {
  activate_dynamic_dispatcher();
  init_promise();
  tspromise *promise = new_promise(promise_prototype);
  const tsfs_path_descriptor *operation = &fs_path_operations[op];
  tsfs_path_args native;
  if (!fs_path_arguments(operation, args, count, &native)) {
    settle(promise, true, tsllvm_rt_take_exception());
    return boxed_object(promise);
  }

  tsfs_operation *request = xrealloc(NULL, sizeof *request);
  *request = (tsfs_operation){
      .worker = {.host.completion.run = complete_fs_operation,
                 .execute = execute_fs_operation},
      .promise = boxed_object(promise),
      .args = native,
      .op = op,
  };
  if (op == FS_PATH_UNLINK &&
      host_ring_unlink(&request->worker.host, request->args.path,
                       &request->promise, &request->error)) {
    request->ring = true;
    return boxed_object(promise);
  }
  int submission_error = host_submit(&request->worker, &request->promise, 1);
  if (submission_error) {
    request->error = submission_error;
    complete_fs_operation(&request->worker.host.completion);
  }
  return boxed_object(promise);
}

NODE_FS_PROMISE(access) { return submit_fs_operation(FS_PATH_ACCESS, args, n); }
NODE_FS_PROMISE(unlink) { return submit_fs_operation(FS_PATH_UNLINK, args, n); }
NODE_FS_PROMISE(rename) { return submit_fs_operation(FS_PATH_RENAME, args, n); }

#include "tsllvm_node_fs_async_files.c"

#undef NODE_FS_PROMISE
