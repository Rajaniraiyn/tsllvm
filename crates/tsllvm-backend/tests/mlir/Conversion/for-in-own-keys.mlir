// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && %tsllvm build %e2e/arrays/for-in-own-keys.js -o "$tmp/keys" && "$tmp/keys" | FileCheck %s

// CHECK: 0|2|marker|inherited|1|last
