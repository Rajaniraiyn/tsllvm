#ifndef TSLLVM_DIALECT_DYN_DYNOWNDATAOPS_TD
#define TSLLVM_DIALECT_DYN_DYNOWNDATAOPS_TD

def Dyn_StableOwnDataOp : Dyn_Op<"object.stable_own_data", [
    MemoryEffects<[MemRead]>]> {
  let summary = "Probe for a stable ordinary own data value without invoking JS";
  let description = [{
    The success result attests that the receiver is nonextensible and the
    property is an ordinary own data property that cannot change value.
    Use the value only on the success edge.
  }];
  let arguments = (ins Dyn_ValueType:$object, Dyn_ValueType:$key,
                       OptionalAttr<I64Attr>:$hinted_slot);
  let results = (outs Dyn_ValueType:$value, I1:$valid);
  let assemblyFormat = "$object `,` $key attr-dict";
}

#endif // TSLLVM_DIALECT_DYN_DYNOWNDATAOPS_TD
