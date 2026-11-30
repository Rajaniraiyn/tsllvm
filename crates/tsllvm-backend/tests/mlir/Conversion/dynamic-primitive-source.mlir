// RUN: %tsllvm emit-mlir %e2e/functions/dynamic-primitive-source.js | FileCheck %s

// CHECK: dyn.null
// CHECK: dyn.binary seq
// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function anonymous(\0A) {\0Anull\0A}"
// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function anonymous(\0A) {\0A0\0A}"
// CHECK: dyn.array.spread
// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function anonymous(\0A) {\0A1e-7\0A}"
// CHECK: dyn.invoke_spread {{.*}} "Build"
// CHECK: dyn.bigint "-81985529216486895"
// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function anonymous(\0A) {\0A-81985529216486895\0A}"
// CHECK: dyn.invoke_spread {{.*}} "Build"
// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function anonymous(\0A) {\0Atrue\0A}"
// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "async function anonymous(\0A) {\0A1e+21\0A}"
// CHECK: dyn.closure @{{.*}}.entry, "anonymous", "function* anonymous(\0A) {\0Afalse\0A}"
// CHECK: dyn.invoke_spread {{.*}} "0, eval"
