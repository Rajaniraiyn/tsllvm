// RUN: %tsllvm build %e2e/intl/with-provider/private-number-format.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build "$(dirname %s)/Conversion/Inputs/intl-exported-number-format.mjs" --emit dyn -o - | FileCheck %s --check-prefix=ESCAPE

// DYN-DAG: dyn.intl.resolve_locale {{.*}}, "number"
// DYN-DAG: dyn.intl.number_en_us
// DYN-DAG: dyn.intl.number_at_locale
// ESCAPE: dyn.intl.number_value
// ESCAPE: dyn.construct
// ESCAPE: dyn.invoke {{.*}}"f.format"
