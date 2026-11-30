// RUN: %tsllvm build %e2e/date/offset-cache.js --emit=dyn -o - | FileCheck %s

// CHECK: dyn.string "getTimezoneOffset"
// CHECK: dyn.invoke {{.*}} "date.getTimezoneOffset"
