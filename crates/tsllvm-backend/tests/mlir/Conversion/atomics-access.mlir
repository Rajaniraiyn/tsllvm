// RUN: %tsllvm build %e2e/arrays/atomics-access.js --emit=dyn -o - | FileCheck %s --check-prefix=ACCESS
// RUN: %tsllvm build %e2e/arrays/atomics-wait.js --emit=dyn -o - | FileCheck %s --check-prefix=WAIT
// RUN: %tsllvm build %e2e/arrays/atomics-access.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=NATIVE
// RUN: %tsllvm build "$(dirname %s)/Inputs/atomics-lazy-dispatch.js" --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=LINK
// RUN: tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; source="$(dirname %s)/Inputs/atomics-lazy-dispatch.js"; %tsllvm build "$source" -o "$tmp/lazy" && "$tmp/lazy" > "$tmp/native" && node "$source" > "$tmp/oracle" && cmp "$tmp/oracle" "$tmp/native"

// ACCESS: dyn.intrinsic.pristine
// ACCESS: dyn.intrinsic.call
// ACCESS-DAG: dyn.realm.get "Atomics", 0
// ACCESS-DAG: dyn.string "load"

// WAIT: dyn.intrinsic.pristine
// WAIT: dyn.intrinsic.call
// WAIT: dyn.string "waitAsync"
// WAIT: dyn.intrinsic.pristine
// WAIT: dyn.intrinsic.call

// NATIVE-DAG: atomicrmw add {{.*}} seq_cst
// NATIVE-DAG: cmpxchg {{.*}} seq_cst seq_cst
// LINK-LABEL: define {{.*}}i32 @main(
// LINK: load ptr, ptr @dynamic_dispatcher
