// ECMAScript cyclic module evaluation over the statically linked graph.
typedef tsv (*tsmodule_entry)(void);
typedef struct tsesm tsesm;

enum { MODULE_LINKED, MODULE_EVALUATING, MODULE_ASYNC, MODULE_EVALUATED };

struct tsesm {
  tsmodule_entry body, prepare;
  tsesm **dependencies, **parents;
  size_t dependency_count, parent_count, parent_capacity;
  tsesm *cycle_root, *stack_next;
  tspromise *evaluation, *body_promise;
  const char *await_warning;
  uint64_t warning_len;
  uint64_t dfs_index, ancestor_index, async_order;
  size_t pending;
  tsv error, require_origin;
  unsigned status;
  bool has_tla, failed, commonjs, visited_for_warning;
};

typedef struct {
  tsesm *stack;
  uint64_t index;
} tsesm_walk;

static tsesm *module_records;
static size_t module_record_count;
static uint64_t module_async_order;
static tspromise *module_entry_evaluation;
static tsesm *module_entry_record;

void tsllvm_rt_module_allocate(uint64_t count) {
  module_records = calloc(count, sizeof *module_records);
  module_record_count = count;
  if (!module_records)
    abort();
}

void tsllvm_rt_module_define(uint64_t id, tsmodule_entry body,
                             tsmodule_entry prepare, uint64_t tla,
                             uint64_t commonjs, uint64_t count) {
  tsesm *module = &module_records[id];
  module->body = body;
  module->prepare = prepare;
  module->has_tla = tla;
  module->commonjs = commonjs;
  module->dependency_count = count;
  module->require_origin = TSV_UNDEFINED;
  if (count)
    module->dependencies = xrealloc(NULL, count * sizeof *module->dependencies);
}

void tsllvm_rt_module_edge(uint64_t id, uint64_t index, uint64_t dependency) {
  module_records[id].dependencies[index] = &module_records[dependency];
}

void tsllvm_rt_module_await_location(uint64_t id, const char *warning,
                                     uint64_t length) {
  module_records[id].await_warning = warning;
  module_records[id].warning_len = length;
}

static void esm_report_unsettled(tsesm *module) {
  if (module->status != MODULE_ASYNC || module->visited_for_warning)
    return;
  module->visited_for_warning = true;
  if (module->await_warning)
    tsllvm_rt_console_write(STDERR_FILENO, module->await_warning,
                            module->warning_len);
  for (size_t i = 0; i < module->dependency_count; ++i)
    esm_report_unsettled(module->dependencies[i]);
}

static void esm_complete(tsesm *module, bool failed, tsv error) {
  module->status = MODULE_EVALUATED;
  module->async_order = 0;
  module->failed = failed;
  module->error = error;
  if (module->evaluation)
    settle(module->evaluation, failed, error);
}

static void esm_reject(tsesm *module, tsv error) {
  if (module->status == MODULE_EVALUATED)
    return;
  esm_complete(module, true, error);
  for (size_t i = 0; i < module->parent_count; ++i)
    esm_reject(module->parents[i], error);
}

typedef struct {
  tsesm **items;
  size_t count, capacity;
} tsesm_ready;

static void esm_gather(tsesm *module, tsesm_ready *ready) {
  for (size_t i = 0; i < module->parent_count; ++i) {
    tsesm *parent = module->parents[i];
    if (parent->status != MODULE_ASYNC || parent->cycle_root->failed ||
        !parent->pending || --parent->pending)
      continue;
    if (ready->count == ready->capacity) {
      ready->capacity = ready->capacity ? ready->capacity * 2 : 4;
      ready->items =
          xrealloc(ready->items, ready->capacity * sizeof *ready->items);
    }
    ready->items[ready->count++] = parent;
    if (!parent->has_tla)
      esm_gather(parent, ready);
  }
}

static int esm_compare_order(const void *left, const void *right) {
  const tsesm *a = *(tsesm *const *)left;
  const tsesm *b = *(tsesm *const *)right;
  return (a->async_order > b->async_order) - (a->async_order < b->async_order);
}

static void esm_execute_async(tsesm *module);

static void esm_deliver(void *target, bool rejected, tsv value) {
  tsesm *module = target;
  module->body_promise = NULL;
  if (rejected) {
    esm_reject(module, value);
    return;
  }
  if (module->status == MODULE_EVALUATED)
    return;
  esm_complete(module, false, TSV_UNDEFINED);
  tsesm_ready ready = {0};
  esm_gather(module, &ready);
  if (ready.count > 1)
    qsort(ready.items, ready.count, sizeof *ready.items, esm_compare_order);
  for (size_t i = 0; i < ready.count; ++i) {
    tsesm *parent = ready.items[i];
    if (parent->status == MODULE_EVALUATED)
      continue;
    if (parent->has_tla)
      esm_execute_async(parent);
    else if (parent->body() == TSV_EXCEPTION)
      esm_reject(parent, tsllvm_rt_take_exception());
    else
      esm_complete(parent, false, TSV_UNDEFINED);
  }
  free(ready.items);
}

static void esm_execute_async(tsesm *module) {
  // The frame factory returns an intrinsic Promise. Attaching an internal
  // reaction bypasses user-overridable then, constructor, and species.
  module->body_promise = as_promise(module->body());
  subscribe(module->body_promise, DELIVER_MODULE, esm_deliver, module);
}

static void esm_wait_on(tsesm *module, tsesm *dependency) {
  ++module->pending;
  if (dependency->parent_count == dependency->parent_capacity) {
    dependency->parent_capacity =
        dependency->parent_capacity ? dependency->parent_capacity * 2 : 4;
    dependency->parents =
        xrealloc(dependency->parents,
                 dependency->parent_capacity * sizeof *dependency->parents);
  }
  dependency->parents[dependency->parent_count++] = module;
}

static tsv esm_visit(tsesm *module, tsesm_walk *walk) {
  if (module->commonjs)
    return module->body();
  if (module->failed) {
    tsllvm_rt_raise(module->error);
    return TSV_EXCEPTION;
  }
  if (module->status != MODULE_LINKED)
    return TSV_UNDEFINED;
  module->status = MODULE_EVALUATING;
  module->dfs_index = module->ancestor_index = walk->index++;
  module->stack_next = walk->stack;
  walk->stack = module;
  if (module->prepare() == TSV_EXCEPTION)
    return TSV_EXCEPTION;
  for (size_t i = 0; i < module->dependency_count; ++i) {
    tsesm *dependency = module->dependencies[i];
    if (esm_visit(dependency, walk) == TSV_EXCEPTION)
      return TSV_EXCEPTION;
    if (dependency->commonjs)
      continue;
    if (dependency->status == MODULE_EVALUATING) {
      if (dependency->ancestor_index < module->ancestor_index)
        module->ancestor_index = dependency->ancestor_index;
    } else {
      dependency = dependency->cycle_root;
      if (dependency->failed) {
        tsllvm_rt_raise(dependency->error);
        return TSV_EXCEPTION;
      }
    }
    if (dependency->async_order)
      esm_wait_on(module, dependency);
  }
  if (module->has_tla || module->pending) {
    module->async_order = ++module_async_order;
    if (!module->pending)
      esm_execute_async(module);
  } else if (module->body() == TSV_EXCEPTION) {
    return TSV_EXCEPTION;
  }

  if (module->ancestor_index == module->dfs_index) {
    tsesm *member;
    do {
      member = walk->stack;
      walk->stack = member->stack_next;
      member->status = member->async_order ? MODULE_ASYNC : MODULE_EVALUATED;
      member->cycle_root = module;
    } while (member != module);
  }
  return TSV_UNDEFINED;
}

static tsv esm_evaluate(tsesm *module) {
  tsesm_walk walk = {0};
  if (esm_visit(module, &walk) == TSV_EXCEPTION) {
    tsv error = tsllvm_rt_take_exception();
    while (walk.stack) {
      tsesm *member = walk.stack;
      walk.stack = member->stack_next;
      member->cycle_root = member;
      esm_complete(member, true, error);
    }
    tsllvm_rt_raise(error);
    return TSV_EXCEPTION;
  }
  return TSV_UNDEFINED;
}

tsv tsllvm_rt_module_evaluate(uint64_t id) {
  tsesm *module = &module_records[id];
  if (module->cycle_root)
    module = module->cycle_root;
  if (module->evaluation)
    return boxed_object(module->evaluation);
  init_promise();
  tspromise *evaluation = new_promise(promise_prototype);
  // This capability is exclusively consumed by the native module loader.
  evaluation->handled = true;
  module->evaluation = evaluation;
  if (esm_evaluate(module) == TSV_EXCEPTION) {
    tsv error = tsllvm_rt_take_exception();
    if (evaluation->state == PROMISE_PENDING)
      settle(evaluation, true, error);
  } else if (module->status == MODULE_EVALUATED) {
    settle(evaluation, false, TSV_UNDEFINED);
  }
  return boxed_object(evaluation);
}

tsv tsllvm_rt_module_require(uint64_t id, uint64_t asynchronous, tsv origin) {
  if (asynchronous) {
    static const char message[] =
        "require() cannot be used on an ESM graph with top-level await. "
        "Use import() instead. To see where the top-level await comes from, "
        "use --experimental-print-required-tla.";
    tsllvm_rt_throw_error("Error", 5, message, sizeof message - 1);
    tsv error = tsllvm_rt_take_exception();
    define(as_object(error), ascii("code"),
           from_str(ascii("ERR_REQUIRE_ASYNC_MODULE")), DATA_PROPERTY);
    tsllvm_rt_raise(error);
    return TSV_EXCEPTION;
  }
  tsesm *module = &module_records[id];
  if (module->status == MODULE_LINKED)
    module->require_origin = origin;
  return esm_evaluate(module->cycle_root ? module->cycle_root : module);
}

tsv tsllvm_rt_module_evaluating(uint64_t id) {
  return from_bool(module_records[id].status == MODULE_EVALUATING);
}

tsv tsllvm_rt_module_require_origin(uint64_t id) {
  return module_records[id].require_origin;
}

static bool esm_import_started(uint64_t id) {
  return module_records[id].status != MODULE_LINKED;
}
