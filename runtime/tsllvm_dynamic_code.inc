// HostEnsureCanCompileStrings for source outside the AOT compilation unit.
// CreateDynamicFunction coerces each argument before consulting host policy.
static tsv dynamic_function(tsv self, tsv receiver, const tsv *args,
                            uint64_t count, tsv new_target) {
  (void)self;
  (void)receiver;
  (void)new_target;
  for (uint64_t i = 0; i < count; ++i) {
    if (!to_string(args[i]))
      return TSV_EXCEPTION;
  }
  static const char message[] =
      "Code generation from strings disallowed for this context";
  tsllvm_rt_throw_error("EvalError", 9, message, sizeof message - 1);
  return TSV_EXCEPTION;
}
