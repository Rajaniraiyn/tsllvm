def Dyn_IntlCanonicalizeLocalesOp : Dyn_Op<"intl.canonicalize_locales"> {
  let summary = "Canonicalize a JavaScript locale list through the native provider";
  let arguments = (ins Dyn_ValueType:$locales);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locales attr-dict";
}

def Dyn_IntlCanonicalizerValueOp : Dyn_Op<"intl.canonicalizer_value"> {
  let summary = "Read the realm's native Intl.getCanonicalLocales function";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_IntlNumberEnUSOp : Dyn_Op<"intl.number_en_us"> {
  let summary = "Format a mathematical value with en-US NumberFormat settings";
  let arguments = (ins Dyn_ValueType:$value, OptionalAttr<StrAttr>:$skeleton,
                       UnitAttr:$parts);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_IntlResolveLocaleOp : Dyn_Op<"intl.resolve_locale"> {
  let summary = "Canonicalize and resolve locales for a native Intl service";
  let arguments = (ins Dyn_ValueType:$locales, StrAttr:$service);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locales `,` $service attr-dict";
}

def Dyn_IntlSupportedLocalesOp : Dyn_Op<"intl.supported_locales"> {
  let summary = "Return canonical locales supported by the native service profile";
  let arguments = (ins Dyn_ValueType:$locales, Dyn_ValueType:$options,
                       StrAttr:$service);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locales `,` $options `,` $service attr-dict";
}

def Dyn_IntlNumberAtLocaleOp : Dyn_Op<"intl.number_at_locale"> {
  let summary = "Format a mathematical value using a resolved native locale";
  let arguments = (ins Dyn_ValueType:$locale, Dyn_ValueType:$value,
                       OptionalAttr<StrAttr>:$skeleton, UnitAttr:$parts);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $value attr-dict";
}

def Dyn_IntlCollatorEnUSOp : Dyn_Op<"intl.collator_en_us"> {
  let summary = "Compare string coercions with en-US Collator";
  let arguments = (ins Dyn_ValueType:$left, Dyn_ValueType:$right,
                       OptionalAttr<I32Attr>:$options, OptionalAttr<StrAttr>:$collation);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$left `,` $right attr-dict";
}

def Dyn_IntlCollatorAtLocaleOp : Dyn_Op<"intl.collator_at_locale"> {
  let summary = "Compare strings at a resolved native locale";
  let arguments = (ins Dyn_ValueType:$locale, Dyn_ValueType:$left, Dyn_ValueType:$right);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $left `,` $right attr-dict";
}

def Dyn_IntlCollatorOptionsOp : Dyn_Op<"intl.collator_options"> {
  let summary = "Read options and resolve a native Collator configuration";
  let arguments = (ins Dyn_ValueType:$locales, Dyn_ValueType:$options,
                       UnitAttr:$locale_compare);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locales `,` $options attr-dict";
}

def Dyn_IntlCollatorValueOp : Dyn_Op<"intl.collator_value"> {
  let summary = "Get the original realm Collator constructor";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_IntlLocaleCompareLookupOp : Dyn_Op<"intl.locale_compare_lookup"> {
  let summary = "Resolve localeCompare before evaluating its call arguments";
  let arguments = (ins Dyn_ValueType:$receiver);
  let results = (outs Dyn_ValueType:$callee);
  let assemblyFormat = "$receiver attr-dict";
}

def Dyn_IntlLocaleCompareInvokeOp : Dyn_Op<"intl.locale_compare_invoke"> {
  let summary = "Call the original string comparison or the resolved method";
  let arguments = (ins Dyn_ValueType:$callee, Dyn_ValueType:$receiver,
                       Variadic<Dyn_ValueType>:$args, StrAttr:$label);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$callee `,` $receiver `(` $args `)` $label attr-dict";
}

def Dyn_IntlDatePrepareOp : Dyn_Op<"intl.date_prepare"> {
  let summary = "Initialize the host zone at a fresh DateTimeFormat constructor";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

def Dyn_IntlDateAtLocaleOp : Dyn_Op<"intl.date_at_locale"> {
  let summary = "TimeClip and format the default date fields at a resolved locale";
  let arguments = (ins Dyn_ValueType:$locale, Dyn_ValueType:$value);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $value attr-dict";
}

def Dyn_IntlDateZoneOp : Dyn_Op<"intl.date_zone"> {
  let summary = "Validate and resolve a DateTimeFormat time zone";
  let arguments = (ins Dyn_ValueType:$name);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$name attr-dict";
}

def Dyn_IntlDateEnUSOp : Dyn_Op<"intl.date_en_us"> {
  let summary = "Format a time value or Date receiver with an en-US date pattern";
  let arguments = (ins Dyn_ValueType:$value, Optional<Dyn_ValueType>:$zone,
                       OptionalAttr<StrAttr>:$skeleton,
                       OptionalAttr<I32Attr>:$styles, UnitAttr:$utc,
                       UnitAttr:$dateReceiver);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value (`zone` $zone^)? attr-dict";
}

def Dyn_IntlDateMethodEnUSOp : Dyn_Op<"intl.date_method_en_us"> {
  let summary = "Format a Date internal time with a native en-US locale method";
  let arguments = (ins Dyn_ValueType:$receiver, I32Attr:$mode);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$receiver `,` $mode attr-dict";
}

def Dyn_IntlDateMethodAtLocaleOp : Dyn_Op<"intl.date_method_at_locale"> {
  let summary = "Format a Date internal time with an optionless locale method";
  let arguments = (ins Dyn_ValueType:$receiver, Dyn_ValueType:$locales, I32Attr:$mode);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$receiver `,` $locales `,` $mode attr-dict";
}

def Dyn_IntlPluralEnUSOp : Dyn_Op<"intl.plural_en_us"> {
  let summary = "Select an en-US plural category";
  let arguments = (ins Dyn_ValueType:$value, OptionalAttr<StrAttr>:$skeleton, UnitAttr:$ordinal);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value attr-dict";
}

def Dyn_IntlRelativeEnUSOp : Dyn_Op<"intl.relative_en_us"> {
  let summary = "Format a relative duration with en-US RelativeTimeFormat";
  let arguments = (ins Dyn_ValueType:$value, Dyn_ValueType:$unit,
                       OptionalAttr<I32Attr>:$options, UnitAttr:$parts);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$value `,` $unit attr-dict";
}

def Dyn_IntlLocaleToStringOp : Dyn_Op<"intl.locale_to_string"> {
  let summary = "Validate and serialize a fresh default Intl.Locale";
  let arguments = (ins Dyn_ValueType:$tag);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$tag attr-dict";
}

def Dyn_IntlLocaleTransformOp : Dyn_Op<"intl.locale_transform"> {
  let summary = "Maximize or minimize the base of a canonical locale";
  let arguments = (ins Dyn_ValueType:$tag, I32Attr:$maximize);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$tag `,` $maximize attr-dict";
}

def Dyn_IntlLocalePropertyOp : Dyn_Op<"intl.locale_property"> {
  let summary = "Read a property of a fresh Intl.Locale with default options";
  let arguments = (ins Dyn_ValueType:$tag, I32Attr:$property);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$tag `,` $property attr-dict";
}

def Dyn_IntlSegmentOptionsOp : Dyn_Op<"intl.segment_options"> {
  let summary = "Read and validate Intl.Segmenter constructor options";
  let arguments = (ins Dyn_ValueType:$options);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$options attr-dict";
}

def Dyn_IntlToStringOp : Dyn_Op<"intl.to_string"> {
  let summary = "Apply the JavaScript ToString operation";
  let arguments = (ins Dyn_ValueType:$input);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$input attr-dict";
}

def Dyn_IntlSegmentContainingEnUSOp : Dyn_Op<"intl.segment_containing_en_us"> {
  let summary = "Find the en-US segment containing a UTF-16 index";
  let arguments = (ins Dyn_ValueType:$granularity, Dyn_ValueType:$text, Dyn_ValueType:$index);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$granularity `,` $text `,` $index attr-dict";
}

def Dyn_IntlListOptionsOp : Dyn_Op<"intl.list_options"> {
  let summary = "Read and validate Intl.ListFormat constructor options";
  let arguments = (ins Dyn_ValueType:$options);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$options attr-dict";
}

def Dyn_IntlListEnUSOp : Dyn_Op<"intl.list_en_us"> {
  let summary = "Format a synchronous iterable of strings with en-US list patterns";
  let arguments = (ins Dyn_ValueType:$options, Dyn_ValueType:$iterable, UnitAttr:$parts);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$options `,` $iterable attr-dict";
}

def Dyn_IntlDisplayOptionsOp : Dyn_Op<"intl.display_options"> {
  let summary = "Read and validate Intl.DisplayNames constructor options";
  let arguments = (ins Dyn_ValueType:$options);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$options attr-dict";
}

def Dyn_IntlDisplayNameEnUSOp : Dyn_Op<"intl.display_name_en_us"> {
  let summary = "Look up a code with resolved en-US Intl.DisplayNames options";
  let arguments = (ins Dyn_ValueType:$options, Dyn_ValueType:$code);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$options `,` $code attr-dict";
}
