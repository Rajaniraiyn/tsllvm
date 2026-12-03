def Dyn_AsyncStartOp : Dyn_Op<"async.start", [Terminator]> {
  let successors = (successor AnySuccessor:$body);
  let assemblyFormat = "$body attr-dict";
}

def Dyn_AwaitPrepareOp : Dyn_Op<"await.prepare"> {
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_AwaitOp : Dyn_Op<"await", [Terminator]> {
  let arguments = (ins Dyn_ValueType:$value, Optional<Dyn_StackPCType>:$site);
  let successors = (successor AnySuccessor:$resume);
  let assemblyFormat = "$value `,` $resume (`at` $site^)? attr-dict";
}

def Dyn_AsyncFrameOp : Dyn_Op<"async.frame"> {
  let arguments = (ins FlatSymbolRefAttr:$entry, ArrayAttr:$layout);
  let results = (outs Dyn_RefType:$result);
  let assemblyFormat = "$entry `,` $layout attr-dict";
}

def Dyn_AsyncRunOp : Dyn_Op<"async.run"> {
  let arguments = (ins Dyn_RefType:$frame);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$frame attr-dict";
}

def Dyn_AsyncParkOp : Dyn_Op<"async.park"> {
  let arguments = (ins Dyn_RefType:$frame, Dyn_ValueType:$value, I64Attr:$state,
                       BoolAttr:$generator, Optional<Dyn_StackPCType>:$site);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$frame `,` $value `,` $state (`at` $site^)? attr-dict";
}

def Dyn_AsyncFunctionOp : Dyn_Op<"async.function"> {
  let arguments = (ins Dyn_ValueType:$function);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$function attr-dict";
}

def Dyn_AsyncInstallOp : Dyn_Op<"async.install"> {
  let assemblyFormat = "attr-dict";
}

def Dyn_AsyncDrainOp : Dyn_Op<"async.drain"> {
  let arguments = (ins BoolAttr:$module);
  let assemblyFormat = "$module attr-dict";
}

def Dyn_AsyncGeneratorStartOp : Dyn_Op<"async_generator.start", [Terminator]> {
  let arguments = (ins Dyn_ValueType:$function);
  let successors = (successor AnySuccessor:$body);
  let assemblyFormat = "$function `,` $body attr-dict";
}

def Dyn_AsyncGeneratorCreateOp : Dyn_Op<"async_generator.create"> {
  let arguments = (ins Dyn_ValueType:$function, FlatSymbolRefAttr:$entry,
                       ArrayAttr:$layout);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$function `,` $entry `,` $layout attr-dict";
}

def Dyn_AsyncGeneratorFunctionOp : Dyn_Op<"async_generator.function"> {
  let arguments = (ins Dyn_ValueType:$function);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$function attr-dict";
}

def Dyn_AsyncGeneratorFrameRefOp : Dyn_Op<"async_generator.frame_ref"> {
  let arguments = (ins Dyn_ValueType:$owner);
  let results = (outs Dyn_RefType:$result);
  let assemblyFormat = "$owner attr-dict";
}

def Dyn_AsyncIteratorOpenOp : Dyn_Op<"async_iterator.open"> {
  let arguments = (ins Dyn_ValueType:$source, StrAttr:$message);
  let results = (outs Dyn_RefType:$record);
  let assemblyFormat = "$source `,` $message attr-dict";
}

def Dyn_AsyncIteratorNextOp : Dyn_Op<"async_iterator.next"> {
  let arguments = (ins Dyn_RefType:$record);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$record attr-dict";
}

def Dyn_AsyncIteratorCloseOp : Dyn_Op<"async_iterator.close"> {
  let arguments = (ins Dyn_RefType:$record);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$record attr-dict";
}

def Dyn_AsyncIteratorCloseNeededOp : Dyn_Op<"async_iterator.close_needed"> {
  let arguments = (ins Dyn_RefType:$record);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$record attr-dict";
}

def Dyn_AsyncIteratorResultOp : Dyn_Op<"async_iterator.result"> {
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_ImportStringOp : Dyn_Op<"async.import_string"> {
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_AsyncRejectedOp : Dyn_Op<"async.rejected"> {
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_ImportModuleOp : Dyn_Op<"async.import"> {
  let arguments = (ins FlatSymbolRefAttr:$loader, FlatSymbolRefAttr:$namespaceEntry,
                       Dyn_RefType:$status, I64Attr:$depth);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$loader `,` $namespaceEntry `,` $status `,` $depth attr-dict";
}

def Dyn_ImportBuiltinOp : Dyn_Op<"async.import_builtin"> {
  let arguments = (ins FlatSymbolRefAttr:$namespaceEntry, Dyn_ValueType:$initialized);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$namespaceEntry `,` $initialized attr-dict";
}

def Dyn_ImportMissingOp : Dyn_Op<"async.import_missing"> {
  let arguments = (ins Dyn_ValueType:$specifier, Dyn_ValueType:$importer);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$specifier `,` $importer attr-dict";
}

def Dyn_AsyncDelegateOp : Dyn_Op<"async_iterator.delegate"> {
  let arguments = (ins Dyn_RefType:$record, I64:$kind, Dyn_ValueType:$input);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$record `,` $kind `,` $input attr-dict";
}

def Dyn_AsyncDelegateActionOp : Dyn_Op<"async_iterator.delegate_action"> {
  let arguments = (ins Dyn_RefType:$record);
  let results = (outs I64:$action);
  let assemblyFormat = "$record attr-dict";
}

def Dyn_AwaitPristineOp : Dyn_Op<"await.pristine"> {
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}
