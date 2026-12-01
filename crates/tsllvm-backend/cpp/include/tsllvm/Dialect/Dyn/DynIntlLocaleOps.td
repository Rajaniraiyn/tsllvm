def Dyn_IntlSupportedValuesOp : Dyn_Op<"intl.supported_values"> {
  let summary = "Return a fresh array from the pinned Intl identifier catalog";
  let arguments = (ins Dyn_ValueType:$key);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$key attr-dict";
}

def Dyn_IntlSupportedValuesValueOp : Dyn_Op<"intl.supported_values_value"> {
  let summary = "Return the realm's original Intl.supportedValuesOf function";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_IntlLocaleValueOp : Dyn_Op<"intl.locale_value"> {
  let summary = "Return the realm's native Intl.Locale constructor";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_IntlLocaleValuesOp : Dyn_Op<"intl.locale_values"> {
  let summary = "Query preferred or available values for a canonical locale tag";
  let arguments = (ins Dyn_ValueType:$locale, I32Attr:$query);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $query attr-dict";
}

def Dyn_IntlLocaleConfigureOp : Dyn_Op<"intl.locale_configure"> {
  let summary = "Read Intl.Locale options and create its canonical locale tag";
  let arguments = (ins Dyn_ValueType:$tag, Dyn_ValueType:$options);
  let results = (outs Dyn_ValueType:$locale);
  let assemblyFormat = "$tag `,` $options attr-dict";
}

def Dyn_IntlLocaleInfoOp : Dyn_Op<"intl.locale_info"> {
  let summary = "Read the canonical locale's week or text information";
  let arguments = (ins Dyn_ValueType:$locale, UnitAttr:$week);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale attr-dict";
}
