def Dyn_IntlPluralConfigureOp : Dyn_Op<"intl.plural_configure"> {
  let summary = "Resolve PluralRules locale, precision and rule type";
  let arguments = (ins Dyn_ValueType:$locales, Dyn_ValueType:$options);
  let results = (outs Dyn_ValueType:$locale, Dyn_ValueType:$skeleton,
                       Dyn_ValueType:$ordinal);
  let assemblyFormat = "$locales `,` $options attr-dict";
}

def Dyn_IntlPluralAtLocaleOp : Dyn_Op<"intl.plural_at_locale"> {
  let summary = "Select a cardinal or ordinal category for the rounded input";
  let arguments = (ins Dyn_ValueType:$locale, Dyn_ValueType:$skeleton,
                       Dyn_ValueType:$ordinal, Dyn_ValueType:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $skeleton `,` $ordinal `,` $value attr-dict";
}
