// Foreign addresses are scalar payloads. Only the wrapper's JS state and its
// registered callback functions contribute managed edges.
static void heap_mark_ffi_library(tsheap_marker *marker,
                                  const tsffi_library *library) {
  heap_mark_properties(marker, &library->object);
  heap_mark_boxed(marker, library->path);
  heap_mark_boxed(marker, library->functions);
  heap_mark_boxed(marker, library->symbols);
  const tsffi_resource *resource = library->resource;
  if (!resource)
    return;
  heap_mark_external(marker, sizeof *resource);
#if defined(FFI_CLOSURES) && FFI_CLOSURES
  for (const tsffi_callback *callback = resource->callbacks; callback;
       callback = callback->next) {
    heap_mark_boxed(marker, callback->function);
    heap_mark_external(marker, ffi_callback_bytes(callback->interface.nargs) +
                                   sizeof(ffi_closure));
  }
#endif
}
