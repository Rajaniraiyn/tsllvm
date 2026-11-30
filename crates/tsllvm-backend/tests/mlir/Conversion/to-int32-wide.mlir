// RUN: %tsllvm build %e2e/numbers/to-int32-wide.js --emit=llvm-ir -O0 -C value-encoding=jsc -o - | FileCheck %s --check-prefix=WIDE

// WIDE-LABEL: define internal {{.*}}i32 @to_int32_slow(
// WIDE-NOT: @fmod
// WIDE: shl i32
// WIDE-NOT: @fmod
// WIDE: ret i32
