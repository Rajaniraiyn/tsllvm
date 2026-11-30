// Included after dense property access and binary view helpers.
tsv tsllvm_rt_object_get_elements_hinted(tsv receiver, tsv key, uint64_t *cache,
                                         uint64_t kind) {
  if (!kind) {
    uint32_t index;
    tsarray *array = own_dense_access(receiver, key, &index);
    if (array && array->rep != ELEMENT_TAGGED)
      return dense_get(array, index);
  } else if (kind <= BIN_TYPE_COUNT && is_plain_object(receiver) &&
             is_typed_array(as_object(receiver)) && is_num(key)) {
    tsview *view = (tsview *)as_object(receiver);
    tselement_type type = (tselement_type)(kind - 1);
    if (view->type == type) {
      double index = to_d(key) + 0.0;
      if (binary_valid_index(view, index))
        return binary_decode(
            type, typed_array_load_bits(view, (uint64_t)index, type));
      return TSV_UNDEFINED;
    }
  }
  return tsllvm_rt_object_get(receiver, key, cache);
}
