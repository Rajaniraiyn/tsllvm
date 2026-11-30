// RUN: %tsllvm build %e2e/intl/with-provider/private-number-format.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: echo 'const f = new Intl.NumberFormat("en-US"); export { f }; f.format(1);' > %t.mjs
// RUN: not %tsllvm build %t.mjs --emit dyn -o - 2>&1 | FileCheck %s --check-prefix=ESCAPE

// DYN-DAG: dyn.intl.resolve_number_locale
// DYN-DAG: dyn.intl.number_en_us
// DYN-DAG: dyn.intl.number_at_locale
// ESCAPE: not supported yet: Intl.NumberFormat
