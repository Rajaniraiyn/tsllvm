#ifndef TSLLVM_DIALECT_DYN_DYNBINDINGOPS_TD
#define TSLLVM_DIALECT_DYN_DYNBINDINGOPS_TD

def Dyn_BindingPresentOp : Dyn_Op<"binding.present", [Pure]> {
  let summary = "Test whether a conditional binding slot contains a value";
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs I1:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_CopyDataPropertiesOp : Dyn_Op<"object.copy_data_properties"> {
  let summary = "Copy enumerable own properties, excluding the given property keys";
  let arguments = (ins Dyn_ValueType:$target, Dyn_ValueType:$source,
                       Variadic<Dyn_ValueType>:$excluded);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$target `,` $source `(` $excluded `)` attr-dict";
}

def Dyn_ArgumentsNewOp : Dyn_Op<"arguments.new"> {
  let arguments = (ins Dyn_ValueType:$function, Dyn_ArgsType:$args, I64:$count,
                       BoolAttr:$mapped);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$function `,` $args `,` $count `,` $mapped attr-dict";
}

def Dyn_ArgumentsMapOp : Dyn_Op<"arguments.map"> {
  let arguments = (ins Dyn_ValueType:$object, Dyn_RefType:$cell, I64Attr:$index);
  let assemblyFormat = "$object `,` $cell `,` $index attr-dict";
}

#endif // TSLLVM_DIALECT_DYN_DYNBINDINGOPS_TD
