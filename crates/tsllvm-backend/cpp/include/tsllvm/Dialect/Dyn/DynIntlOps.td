def Dyn_IntlCanonicalizeLocalesOp : Dyn_Op<"intl.canonicalize_locales"> {
  let summary = "Canonicalize a JavaScript locale list through the native provider";
  let arguments = (ins Dyn_ValueType:$locales);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locales attr-dict";
}

def Dyn_IntlNumberEnUSOp : Dyn_Op<"intl.number_en_us"> {
  let summary = "Format a mathematical value with default en-US NumberFormat";
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_IntlCollatorEnUSOp : Dyn_Op<"intl.collator_en_us"> {
  let summary = "Compare string coercions with default en-US Collator";
  let arguments = (ins Dyn_ValueType:$left, Dyn_ValueType:$right);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$left `,` $right attr-dict";
}

def Dyn_IntlDatePrepareOp : Dyn_Op<"intl.date_prepare"> {
  let summary = "Initialize the host zone at a fresh DateTimeFormat constructor";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_IntlDateEnUSOp : Dyn_Op<"intl.date_en_us"> {
  let summary = "TimeClip and format a value with the default en-US date pattern";
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_IntlPluralEnUSOp : Dyn_Op<"intl.plural_en_us"> {
  let summary = "Select a default en-US cardinal plural category";
  let arguments = (ins Dyn_ValueType:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_IntlRelativeEnUSOp : Dyn_Op<"intl.relative_en_us"> {
  let summary = "Format a relative duration with default en-US options";
  let arguments = (ins Dyn_ValueType:$value, Dyn_ValueType:$unit);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value `,` $unit attr-dict";
}

def Dyn_IntlLocaleToStringOp : Dyn_Op<"intl.locale_to_string"> {
  let summary = "Validate and serialize a fresh default Intl.Locale";
  let arguments = (ins Dyn_ValueType:$tag);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$tag attr-dict";
}
