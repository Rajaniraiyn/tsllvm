// The first parent is an internal slot, even when the Module object escapes.
static tsprivate *cjs_parent_slot(tsv receiver) {
  if (!is_object(receiver))
    return NULL;
  return find_private(as_object(receiver)->private_elements, TSV_UNDEFINED,
                      ascii("CommonJS first parent"));
}

static tsv cjs_parent(tsv receiver) {
  tsprivate *slot = cjs_parent_slot(receiver);
  return slot ? slot->value : TSV_UNDEFINED;
}

static void cjs_set_parent(tsv receiver, tsv parent) {
  tsprivate *slot = cjs_parent_slot(receiver);
  if (slot)
    slot->value = parent;
  else if (is_object(receiver))
    add_private(&as_object(receiver)->private_elements, TSV_UNDEFINED,
                ascii("CommonJS first parent"), PRIVATE_FIELD, parent);
}

static tsv cjs_get_parent(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          NATIVE_NEW_TARGET) {
  (void)self;
  (void)args;
  (void)n;
  return cjs_parent(receiver);
}

static tsv cjs_put_parent(tsv self, tsv receiver, const tsv *args, uint64_t n,
                          NATIVE_NEW_TARGET) {
  (void)self;
  cjs_set_parent(receiver, tsllvm_rt_arg(args, n, 0));
  return TSV_UNDEFINED;
}

tsv tsllvm_rt_cjs_install_parent(tsv receiver) {
  tsaccessor *accessor = heap_alloc(sizeof *accessor);
  *accessor = (tsaccessor){native(cjs_get_parent, "deprecated", 0),
                           native(cjs_put_parent, "deprecated", 0)};
  define(as_object(receiver), ascii("parent"), (uintptr_t)accessor, ACCESSOR);
  return receiver;
}

tsv tsllvm_rt_cjs_child(tsv parent, tsv child, uint64_t mode) {
  if (mode == 0)
    cjs_set_parent(child, parent);
  if (nullish(parent))
    return TSV_UNDEFINED;
  tsv children = get_property(parent, ascii("children"));
  if (children == TSV_EXCEPTION)
    return children;
  if (mode == 2) {
    tsv array = is_array_exotic(children, "IsArray");
    if (array != TSV_TRUE)
      return array;
    tsv index =
        array_index_of(TSV_UNDEFINED, children, &child, 1, TSV_UNDEFINED);
    if (index == TSV_EXCEPTION || to_d(index) < 0)
      return index;
    tsv args[] = {index, from_d(1)};
    return array_splice(TSV_UNDEFINED, children, args, 2, TSV_UNDEFINED);
  }
  if (!truthy(children))
    return TSV_UNDEFINED;
  if (mode == 1) {
    tsv seen =
        array_includes(TSV_UNDEFINED, children, &child, 1, TSV_UNDEFINED);
    if (seen != TSV_FALSE)
      return seen;
  }
  return array_push(TSV_UNDEFINED, children, &child, 1, TSV_UNDEFINED);
}
