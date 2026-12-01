// RUN: %tsllvm build %e2e/date/offset-cache.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=PLAIN
// RUN: %tsllvm build %e2e/modules/realm-computed-builtins.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=PLAIN
// RUN: %tsllvm build %e2e/intl/with-provider/date-locale-computed.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=COMPUTED

// PLAIN-NOT: @tsllvm_icu_
// PLAIN: define {{.*}} @tsjs_main(
// PLAIN-NOT: @tsllvm_icu_
// COMPUTED: @tsllvm_icu_date_with_options
