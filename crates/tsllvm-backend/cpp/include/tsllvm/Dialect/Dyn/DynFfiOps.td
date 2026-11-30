//===- DynFfiOps.td - Foreign function binding ---------------*- tablegen -*-===//

def Dyn_FfiOpenOp : Dyn_Op<"ffi.open"> {
  let summary = "Open a native library and bind compiled C ABI wrapper entries";
  let arguments = (ins Dyn_ValueType:$callee, Variadic<Dyn_ValueType>:$args,
                       ArrayAttr:$entries, UnitAttr:$linked);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$callee `(` $args `)` $entries attr-dict";
}
