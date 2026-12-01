def Dyn_IntlDisplayValueOp : Dyn_Op<"intl.display_value"> {
  let summary = "Return the realm's original native Intl.DisplayNames constructor";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_IntlDisplayConfigureOp : Dyn_Op<"intl.display_configure"> {
  let summary = "Resolve a DisplayNames locale and scalar configuration";
  let arguments = (ins Dyn_ValueType:$locales, Dyn_ValueType:$options);
  let results = (outs Dyn_ValueType:$locale, Dyn_ValueType:$configuration);
  let assemblyFormat = "$locales `,` $options attr-dict";
}

def Dyn_IntlDisplayNameOp : Dyn_Op<"intl.display_name"> {
  let summary = "Look up a code through the localized ICU display service";
  let arguments = (ins Dyn_ValueType:$locale, Dyn_ValueType:$configuration,
                       Dyn_ValueType:$code);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $configuration `,` $code attr-dict";
}
