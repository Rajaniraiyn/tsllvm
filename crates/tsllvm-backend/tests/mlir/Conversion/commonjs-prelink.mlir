// RUN: %tsllvm build %e2e/modules/modules-cjs-prelink/main.mjs --emit=dyn -o - | FileCheck %s
// RUN: %tsllvm build %e2e/modules/modules-cjs-prelink-async/main.mjs --emit=dyn -o - | FileCheck %s --check-prefix=ASYNC
// RUN: %tsllvm build %e2e/modules/modules-cjs-require-async/main.cjs --emit=dyn -o - | FileCheck %s --check-prefix=REQUIRE

// CHECK-LABEL: func.func @mod0.load()
// CHECK: func.call @mod0.link_cjs()
// CHECK: func.call @mod1.import()
// CHECK: func.call @mod2.import()
// CHECK-LABEL: func.func @mod2.activate
// CHECK: %pendingWrapper = dyn.cjs.take_wrapper %current
// CHECK: ^evaluate(%pendingWrapper, %current : !dyn.value, !dyn.value)
// CHECK: %initial = dyn.object.get %module, %key
// CHECK: dyn.object.set %wrapper, %key, %initial
// CHECK-LABEL: func.func @mod3.eval(%wrapper: !dyn.value, %receiver_raw:
// CHECK-NEXT: %receiver = dyn.realm.sloppy_receiver %receiver_raw
// CHECK-LABEL: func.func @mod0.link_cjs()
// CHECK: func.call @mod1.prelink()
// CHECK: func.call @mod2.prelink()
// CHECK-LABEL: func.func @mod2.prelink()
// CHECK: func.call @mod2.open(%void)
// CHECK: dyn.cjs.stage_wrapper %module, %wrapper
// CHECK: dyn.object.set %cache, %filename, %module

// ASYNC-LABEL: func.func @mod0.link_cjs()
// ASYNC: func.call @mod2.prelink()
// ASYNC: func.call @mod3.prelink()
// ASYNC-LABEL: func.func @tsjs_main()
// ASYNC: func.call @mod0.link_cjs()
// ASYNC: dyn.module.entry 0

// REQUIRE-LABEL: func.func @mod1.load()
// REQUIRE: dyn.module.require 1, true
// REQUIRE-LABEL: func.func @mod1.require_esm(
// REQUIRE: func.call @mod1.link_cjs()
// REQUIRE: dyn.cjs.async_module
