#ifndef TSLLVM_DIALECT_DYN_DYNINDEXEDACCESSOPS_TD
#define TSLLVM_DIALECT_DYN_DYNINDEXEDACCESSOPS_TD

def Dyn_ObjectGetI32Op : Dyn_Op<"object.get_i32"> {
  let summary = "Read a property whose Number key fits signed i32";
  let arguments = (ins Dyn_ValueType:$object, I32:$key);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$object `,` $key attr-dict";
}

def Dyn_ObjectSetI32Op : Dyn_Op<"object.set_i32"> {
  let summary = "Write a property whose Number key fits signed i32";
  let arguments = (ins Dyn_ValueType:$object, I32:$key,
                       Dyn_ValueType:$value, I64Attr:$mode);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$object `,` $key `,` $value `,` $mode attr-dict";
}

#endif
