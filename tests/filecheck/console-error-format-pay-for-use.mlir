// RUN: %tsllvm build %e2e/console/format.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=PLAIN --implicit-check-not=put_inspect_error --implicit-check-not=inspect_error_text --implicit-check-not=put_inspect_prefix
// RUN: %tsllvm build %e2e/console/print-errors.cjs --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=ERRORS

// Console calls that cannot print an Error do not link the runtime Error
// formatter.
// PLAIN: define {{.*}} @main(

// ERRORS: define {{.*}} @put_inspect_error(
