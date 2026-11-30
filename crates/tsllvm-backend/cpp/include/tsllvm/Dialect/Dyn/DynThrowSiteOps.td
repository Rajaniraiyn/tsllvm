def Dyn_RaiseAtOp : Dyn_Op<"raise_at"> {
  let summary = "Raise a value with a source excerpt for fatal reporting";
  let arguments = (ins Dyn_ValueType:$value, StrAttr:$excerpt);
  let assemblyFormat = "$value `,` $excerpt attr-dict";
}

def Dyn_ExceptionSiteOp : Dyn_Op<"exception_site"> {
  let summary = "Read the pending exception's native source record address";
  let results = (outs I64:$site);
  let assemblyFormat = "attr-dict";
}

def Dyn_ResumeRaiseOp : Dyn_Op<"resume_raise"> {
  let summary = "Restore a saved throw and its source record";
  let arguments = (ins Dyn_ValueType:$value, I64:$site);
  let assemblyFormat = "$value `,` $site attr-dict";
}
