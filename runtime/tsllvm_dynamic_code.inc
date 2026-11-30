static tsv reject_dynamic_source(void) {
  static const char message[] =
      "Code generation from strings disallowed for this context";
  tsllvm_rt_throw_error("EvalError", 9, message, sizeof message - 1);
  return TSV_EXCEPTION;
}

// CreateDynamicFunction coerces each argument before consulting host policy.
static tsv reject_dynamic_function(const tsv *args, uint64_t count) {
  for (uint64_t i = 0; i < count; ++i) {
    if (!to_string(args[i]))
      return TSV_EXCEPTION;
  }
  return reject_dynamic_source();
}

static tsv dynamic_function_prototype(tsv self, tsv new_target, size_t offset,
                                      const tsv *primary, void (*initialize)(void)) {
  if (new_target == TSV_UNDEFINED)
    new_target = self;
  return prototype_from_constructor(new_target, offset, primary, initialize);
}

static tsv dynamic_function(tsv self, tsv receiver, const tsv *args,
                            uint64_t count, tsv new_target) {
  (void)receiver;
  if (count)
    return reject_dynamic_function(args, count);
  init_intrinsics();
  tsv prototype =
      dynamic_function_prototype(self, new_target,
                                 offsetof(tsrealm, state_function_prototype),
                                 &primary_function_prototype, init_intrinsics);
  if (prototype == TSV_EXCEPTION)
    return prototype;
  tsv fn = tsllvm_rt_closure(empty_function, from_str(ascii("anonymous")),
                             from_str(ascii("function anonymous(\n) {\n\n}")),
                             0, true, 0);
  init_function(fn);
  as_object(fn)->properties.prototype = prototype;
  return fn;
}
