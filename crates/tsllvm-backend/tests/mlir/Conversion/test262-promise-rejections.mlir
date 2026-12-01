// RUN: %tsllvm build %e2e/test262-host/synchronous-promise-assertions.js --test262-host --emit=dyn -o - | FileCheck %s --check-prefix=HOST
// RUN: %tsllvm build %e2e/test262-host/synchronous-promise-assertions.js --emit=dyn -o - | FileCheck %s --check-prefix=NODE

// HOST-LABEL: func.func @tsjs_test262_main()
// HOST: dyn.realm.get "Promise", 0
// HOST: dyn.async.drain
// HOST-LABEL: func.func @tsjs_main()
// HOST: dyn.test262.install
// HOST-NEXT: func.call @tsjs_test262_main()

// NODE-LABEL: func.func @tsjs_main
// NODE-NOT: dyn.test262.install
// NODE: dyn.realm.get "Promise", 0
// NODE: dyn.async.drain
