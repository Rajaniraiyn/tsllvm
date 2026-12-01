// RUN: TSLLVM_TEST262_FIXTURE_COMPILER=%tsllvm node --test --test-reporter=tap --test-name-pattern='stages cyclic Test262 fixtures' scripts/test262-exec.test.ts | FileCheck %s

// CHECK: ok 1 - checks indirect exports after resolving the raw companion
// CHECK: ok 1 - stages cyclic Test262 fixtures through an ordinary module
