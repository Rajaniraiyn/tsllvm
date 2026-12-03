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

def Dyn_StackFormatFrameOp : Dyn_Op<"stack.format_frame"> {
  let summary = "Format a recorded logical PC as one Node stack frame";
  let description = [{
    Bare formatting omits the stack line prefix for CallSite.toString.
    Returns undefined if the logical PC is absent.
  }];
  let arguments = (ins Dyn_StackPCType:$site, UnitAttr:$bare);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$site attr-dict";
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

def Dyn_StackActiveSiteOp : Dyn_Op<"stack.active_site"> {
  let summary = "Read the logical PC at a depth in the active stack";
  let arguments = (ins I64:$depth);
  let results = (outs Dyn_StackPCType:$site);
  let assemblyFormat = "$depth attr-dict";
}

def Dyn_StackCaptureOp : Dyn_Op<"stack.capture"> {
  let summary = "Install a lazy stack snapshot on an object";
  let arguments = (ins Dyn_ValueType:$target, Optional<Dyn_ValueType>:$skip);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$target (`through` $skip^)? attr-dict";
}
