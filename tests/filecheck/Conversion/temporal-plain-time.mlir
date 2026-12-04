// RUN: %tsllvm build %e2e/temporal/plain-time-size.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=TIME --implicit-check-not=@temporal_rs_Instant
// RUN: %tsllvm build %e2e/temporal/instant-size.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=INSTANT --implicit-check-not=@temporal_rs_PlainTime
// TIME: define internal {{.*}} @temporal_rs_PlainTime_from_utf16(
// INSTANT: define internal {{.*}} @temporal_rs_Instant_from_utf16(
