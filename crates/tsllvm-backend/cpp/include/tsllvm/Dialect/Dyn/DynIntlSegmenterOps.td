def Dyn_IntlSegmenterValueOp : Dyn_Op<"intl.segmenter_value"> {
  let summary = "Return the original realm's native Intl.Segmenter constructor";
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "attr-dict";
}

// Native Segmenter operations for immediate uses of the original constructor.
def Dyn_IntlSegmentConfigureOp : Dyn_Op<"intl.segment_configure"> {
  let summary = "Resolve Segmenter locale and granularity without materializing a formatter";
  let arguments = (ins Dyn_ValueType:$locales, Dyn_ValueType:$options);
  let results = (outs Dyn_ValueType:$locale, Dyn_ValueType:$granularity);
  let assemblyFormat = "$locales `,` $options attr-dict";
}

def Dyn_IntlSegmentContainingOp : Dyn_Op<"intl.segment_containing"> {
  let summary = "Return the ICU segment at a UTF-16 offset";
  let arguments = (ins Dyn_ValueType:$locale, Dyn_ValueType:$granularity,
                       Dyn_ValueType:$input, Dyn_ValueType:$index);
  let results = (outs Dyn_ValueType:$result);
  let assemblyFormat = "$locale `,` $granularity `,` $input `,` $index attr-dict";
}
