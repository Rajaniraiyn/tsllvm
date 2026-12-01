// RUN: %tsllvm build %e2e/intl/with-provider/qualified-lookups.js --emit dyn -o - | FileCheck %s --check-prefix=READ
// RUN: printf 'console.log(globalThis.Intl);' > %t.js
// RUN: not %tsllvm build %t.js --emit dyn -o - 2>&1 | FileCheck %s --check-prefix=ESCAPE
// RUN: printf 'globalThis.Intl = {}; console.log(globalThis.Intl.NumberFormat);' > %t.js
// RUN: not %tsllvm build %t.js --emit dyn -o - 2>&1 | FileCheck %s --check-prefix=ESCAPE

// READ-DAG: dyn.intl.number_value
// READ-DAG: dyn.intl.canonicalize_locales
// ESCAPE: not supported yet: the Intl namespace object
