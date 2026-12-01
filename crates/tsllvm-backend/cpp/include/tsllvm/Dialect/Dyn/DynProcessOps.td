def Dyn_ProcessEntryOp : Dyn_Op<"process.entry"> {
  let summary = "Publish the disk entry path to the native process facade";
  let arguments = (ins Dyn_ValueType:$entry);
  let assemblyFormat = "$entry attr-dict";
}
