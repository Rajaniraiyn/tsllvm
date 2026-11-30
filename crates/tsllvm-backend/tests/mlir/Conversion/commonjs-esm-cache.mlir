// RUN: %tsllvm build %e2e/modules/modules-cjs-esm-cache/main.cjs --emit=dyn -o - | FileCheck %s

// CHECK-LABEL: func.func @mod0.require
// CHECK: func.call @mod1.load_from(%parent)
// CHECK-LABEL: func.func @mod1.activate
// CHECK: func.call @cjs.cache.get()
// CHECK: func.call @mod1.require_esm(%wrapper, %parent)
// CHECK: dyn.exception_site
// CHECK: dyn.resume_raise
// CHECK-LABEL: func.func @mod1.require_esm
// CHECK: func.call @mod1.load()
// CHECK: func.call @mod1.require_namespace.create()
// CHECK: dyn.object.set
// CHECK: dyn.cjs.async_module %parent,
