// RUN: %tsllvm build %e2e/intl/with-provider/qualified-lookups.js --emit dyn -o - | FileCheck %s --check-prefix=READ
// RUN: ( ! %tsllvm build "$(dirname %s)/Conversion/Inputs/intl-namespace-escape.js" --emit dyn -o - 2>&1 ) | FileCheck %s --check-prefix=ESCAPE
// RUN: ( ! %tsllvm build "$(dirname %s)/Conversion/Inputs/intl-namespace-replacement.js" --emit dyn -o - 2>&1 ) | FileCheck %s --check-prefix=ESCAPE

// READ-DAG: dyn.intl.number_value
// READ-DAG: dyn.intl.canonicalize_locales
// ESCAPE: not supported yet: the Intl namespace object
