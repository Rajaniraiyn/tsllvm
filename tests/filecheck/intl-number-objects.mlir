// RUN: %tsllvm build %e2e/intl/with-provider/number-objects.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: %tsllvm build %e2e/intl/with-provider/number-objects.js --emit mlir-llvm -o - | FileCheck %s --check-prefix=NATIVE

// DYN: dyn.intl.number_value
// DYN: dyn.construct
// DYN: dyn.object.get {{.*}}
// DYN: dyn.invoke {{.*}}"saved"
// NATIVE: llvm.mlir.addressof @tsllvm_icu_numbering_system
// NATIVE: llvm.call @tsllvm_rt_intl_number_value
