// RUN: %tsllvm build %e2e/temporal/instant-size.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=INSTANT
// RUN: %tsllvm build %e2e/temporal/size.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=DURATION --implicit-check-not=@temporal_rs_Instant
// INSTANT: define internal {{.*}} @temporal_rs_Instant_from_utf16(
// DURATION: define internal {{.*}} @temporal_rs_Duration_create(
