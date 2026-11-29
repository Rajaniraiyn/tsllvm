// Included by DynOps.td after the shared value and reference types.

def Dyn_BinaryFloat64SpanOp : Dyn_Op<"binary.f64_span", [MemoryEffects<[MemRead]>]> {
  let summary = "Prove a fixed interval of Float64Array storage before a loop";
  let arguments = (ins Dyn_ValueType:$view, Dyn_ValueType:$initial,
                       I64Attr:$count);
  let results = (outs Dyn_RefType:$span, I1:$valid);
  let assemblyFormat = "$view `,` $initial `,` $count attr-dict";
}

def Dyn_BinaryFloat64LoadOp : Dyn_Op<"binary.f64_load", [MemoryEffects<[MemRead]>]> {
  let summary = "Load a double at an index in a proven live Float64 interval";
  let arguments = (ins Dyn_RefType:$span, I64:$index);
  let results = (outs F64:$value);
  let assemblyFormat = "$span `,` $index attr-dict";
}

def Dyn_BinaryFloat64StoreOp : Dyn_Op<"binary.f64_store", [MemoryEffects<[MemWrite]>]> {
  let summary = "Store a double at an index in a proven live Float64 interval";
  let arguments = (ins Dyn_RefType:$span, I64:$index, F64:$value);
  let assemblyFormat = "$span `,` $index `,` $value attr-dict";
}
