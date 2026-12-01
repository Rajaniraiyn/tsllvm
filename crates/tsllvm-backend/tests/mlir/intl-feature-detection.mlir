// RUN: %tsllvm build %e2e/intl/with-provider/feature-detection.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: printf 'console.log(typeof Intl);' > %t.js
// RUN: %tsllvm build %t.js --emit llvm-ir -o - | FileCheck %s --check-prefix=TYPEOF --implicit-check-not=@tsllvm_icu_

// DYN-DAG: dyn.string "object"
// DYN-DAG: dyn.intl.number_value
// DYN-DAG: dyn.intl.canonicalizer_value
// DYN-DAG: dyn.invoke_spread
// TYPEOF: define {{.*}} @tsjs_main
