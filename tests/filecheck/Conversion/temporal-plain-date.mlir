// RUN: %tsllvm build %e2e/temporal/plain-date-size.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=DATE --implicit-check-not=@temporal_rs_PlainTime
// RUN: %tsllvm build %e2e/temporal/plain-time-size.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=TIME --implicit-check-not=@temporal_rs_PlainDate
// DATE: define internal {{.*}} @temporal_rs_PlainDate_from_parsed(
// TIME: define internal {{.*}} @temporal_rs_PlainTime_from_utf16(
