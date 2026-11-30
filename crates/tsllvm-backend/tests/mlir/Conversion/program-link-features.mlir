// RUN: %tsllvm build %e2e/console/console_native.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=PRUNED --implicit-check-not=@init_core_intrinsics --implicit-check-not=@upper_case --implicit-check-not=@inspect_object --implicit-check-not=@error_call
// RUN: %tsllvm build %e2e/console/console_native.js --emit=llvm-ir -O2 -C keep-builtins=all -o - | FileCheck %s --check-prefix=FULL
// RUN: %tsllvm build %e2e/modules/realm-computed-builtins.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=FULL
// RUN: %tsllvm build %e2e/bigint/bigint-closed-world.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=BIGINT --implicit-check-not=@upper_case

// RUN: expected=$(node %e2e/bigint/bigint-closed-world.js | base64) && actual=$(%tsllvm run -C keep-builtins=all %e2e/bigint/bigint-closed-world.js | base64) && test "$expected" = "$actual"

// PRUNED-LABEL: define {{.*}}@main(
// FULL: @upper_case = internal constant
// FULL-LABEL: define {{.*}}@main(
// BIGINT: define {{.*}}@big_mul_mag(
