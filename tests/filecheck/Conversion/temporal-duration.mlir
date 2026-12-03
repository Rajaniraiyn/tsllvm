// RUN: %tsllvm build %e2e/temporal/duration.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=DURATION
// RUN: %tsllvm build %e2e/console/console_hello.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=WITHOUT --implicit-check-not=temporal_rs_Duration
// RUN: %tsllvm build %e2e/temporal/host-detach.js --test262-host --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=WITHOUT --implicit-check-not=temporal_rs_Duration
// RUN: %tsllvm build %e2e/temporal/host-assertion.js --test262-host --script --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=WITHOUT --implicit-check-not=temporal_rs_Duration
// DURATION: define internal {{.*}} @temporal_rs_Duration_create(
// WITHOUT: define {{.*}} @main(
