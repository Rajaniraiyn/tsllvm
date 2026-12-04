// RUN: %tsllvm build %e2e/temporal/duration.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=DURATION
// RUN: %tsllvm build %e2e/console/console_hello.js --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=WITHOUT --implicit-check-not=temporal_rs_Duration
// RUN: %tsllvm build %e2e/temporal/host-detach.js --test262-host --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=WITHOUT --implicit-check-not=temporal_rs_Duration
// RUN: %tsllvm build %e2e/temporal/host-assertion.js --test262-host --script --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=WITHOUT --implicit-check-not=temporal_rs_Duration
// The left operand of `in` is the key. A literal key other than Temporal does not expose it through an escaped realm receiver.
// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && echo 'function r() { return this; } const realm = r(); console.log("a" in { a: 1 }, typeof realm);' > "$tmp/in.js" && %tsllvm build "$tmp/in.js" --emit llvm-ir -O0 -o - | FileCheck %s --check-prefix=WITHOUT --implicit-check-not=temporal_rs_Duration
// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && echo 'console.log("Temporal" in globalThis)' > "$tmp/in.js" && %tsllvm build "$tmp/in.js" -o "$tmp/in" && "$tmp/in" | FileCheck %s --check-prefix=IN
// DURATION: define internal {{.*}} @temporal_rs_Duration_create(
// WITHOUT: define {{.*}} @main(
// IN: true
