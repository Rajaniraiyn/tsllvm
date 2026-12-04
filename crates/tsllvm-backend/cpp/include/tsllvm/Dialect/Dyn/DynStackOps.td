def Dyn_StackSiteOp : Dyn_Op<"stack.site", [Pure]> {
  let summary = "Get the logical PC of a source-backed stack frame";
  // The source is an attribute so CSE preserves distinct sites.
  let arguments = (ins StrAttr:$display_name, AnyAttr:$source,
                       OptionalAttr<I32Attr>:$utf16_column,
                       OptionalAttr<I32Attr>:$utf16_position,
                       OptionalAttr<I32Attr>:$enclosing_line,
                       OptionalAttr<I32Attr>:$enclosing_column,
                       OptionalAttr<StrAttr>:$fatal_excerpt,
                       UnitAttr:$async_frame, UnitAttr:$constructor_frame,
                       UnitAttr:$commonjs_entry, UnitAttr:$esm_entry,
                       UnitAttr:$strict_frame, UnitAttr:$eval_frame,
                       UnitAttr:$eval_source_url, UnitAttr:$eval_builtin);
  let results = (outs Dyn_StackPCType:$site);
  let assemblyFormat = "$display_name `,` $source attr-dict";
}

def Dyn_StackEnterOp : Dyn_Op<"stack.enter", [AttrSizedOperandSegments]> {
  let summary = "Publish a source site for the duration of a call";
  let arguments = (ins Dyn_StackPCType:$site, Optional<Dyn_ValueType>:$identity,
                       Optional<Dyn_ValueType>:$receiver);
  let results = (outs Dyn_StackFrameType:$frame);
  let assemblyFormat = "$site (`as` $identity^)? (`with` $receiver^)? attr-dict";
}

def Dyn_StackLeaveOp : Dyn_Op<"stack.leave"> {
  let summary = "Restore the caller's logical frame";
  let arguments = (ins Dyn_StackFrameType:$frame);
  let assemblyFormat = "$frame attr-dict";
}

def Dyn_StackGuardOp : Dyn_Op<"stack.guard"> {
  let summary = "Check the native stack limit at function entry";
  let description = [{
    Returns the exception token with a pending RangeError when the native
    stack is below the current thread's limit, and undefined otherwise.
  }];
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}
