// RUN: %tsllvm build %e2e/control/using-loops.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.disposal.open false
// CHECK: dyn.disposal.add
// CHECK: dyn.disposal.close
// CHECK: dyn.iterator.open
// CHECK: dyn.iterator.step
// CHECK: dyn.disposal.open false
// CHECK: dyn.disposal.add
// CHECK: dyn.disposal.close
// CHECK: dyn.iterator.close
// CHECK: dyn.disposal.open true
// CHECK: dyn.disposal.add
// CHECK: dyn.disposal.close
