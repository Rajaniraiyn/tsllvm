def Dyn_StackSiteOp : Dyn_Op<"stack.site", [Pure]> {
  let summary = "Get the logical PC of a source-backed stack frame";
  // The source is an attribute so CSE preserves distinct sites.
  let arguments = (ins StrAttr:$display_name, AnyAttr:$source,
                       OptionalAttr<I32Attr>:$utf16_column);
  let results = (outs Dyn_StackPCType:$site);
  let assemblyFormat = "$display_name `,` $source attr-dict";
}

def Dyn_StackFormatFrameOp : Dyn_Op<"stack.format_frame"> {
  let summary = "Format a recorded logical PC as one ordinary Node stack frame";
  let arguments = (ins Dyn_StackPCType:$site);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$site attr-dict";
}
