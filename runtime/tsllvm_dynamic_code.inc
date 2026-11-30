// HostEnsureCanCompileStrings for source outside the AOT compilation unit.
// CreateDynamicFunction coerces each argument before consulting host policy.
static tsv dynamic_function(tsv self, tsv receiver, const tsv *args,
                            uint64_t count, tsv new_target) {
  (void)receiver;
  if (!count) {
    init_intrinsics();
    // The empty parameter list and body are known even at indirect sites.
    tsv prototype = function_prototype;
    if (new_target != TSV_UNDEFINED && new_target != self) {
      tsv candidate = get_property(new_target, key_prototype());
      if (candidate == TSV_EXCEPTION)
        return candidate;
      if (is_object(candidate))
        prototype = candidate;
    }
    tsv fn = tsllvm_rt_closure(empty_function, from_str(ascii("anonymous")),
                               from_str(ascii("function anonymous(\n) {\n\n}")),
                               0, true, 0);
    init_function(fn);
    as_object(fn)->properties.prototype = prototype;
    return fn;
  }
  for (uint64_t i = 0; i < count; ++i) {
    if (!to_string(args[i]))
      return TSV_EXCEPTION;
  }
  static const char message[] =
      "Code generation from strings disallowed for this context";
  tsllvm_rt_throw_error("EvalError", 9, message, sizeof message - 1);
  return TSV_EXCEPTION;
}
