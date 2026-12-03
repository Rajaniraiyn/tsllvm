// RUN: %tsllvm build %e2e/arrays/atomics-access.js --emit=dyn -o - | FileCheck %s --check-prefix=ACCESS
// RUN: %tsllvm build %e2e/arrays/atomics-wait.js --emit=dyn -o - | FileCheck %s --check-prefix=WAIT
// RUN: %tsllvm build %e2e/arrays/atomics-access.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=NATIVE
// RUN: if [[ "$(uname -s):$(uname -m)" == Darwin:arm64 ]]; then work=$(mktemp -d); trap 'rm -rf "$work"' EXIT; %tsllvm build %e2e/arrays/atomics-access.js --emit=obj -O0 -o "$work/atomics.o" && otool -hv "$work/atomics.o" | FileCheck %s --check-prefix=MACHO; fi
// RUN: %tsllvm build %e2e/arrays/atomics-lazy-dispatch.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=LINK
// RUN: %tsllvm build %e2e/arrays/atomics-realm-receiver.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=LINK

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
// MACHO: MH_MAGIC_64 ARM64 {{.*}} OBJECT
// LINK-LABEL: define {{.*}}i32 @main(
// LINK: load ptr, ptr @dynamic_dispatcher
