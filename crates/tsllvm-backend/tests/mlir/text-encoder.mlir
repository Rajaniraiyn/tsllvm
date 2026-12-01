// RUN: %tsllvm build %e2e/text/encoder.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=LOWER
// RUN: %tsllvm build %e2e/text/encoder.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=KEEP
// RUN: %tsllvm build %e2e/console/console_hello.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=DROP --implicit-check-not=simdutf --implicit-check-not=text_encoder

// LOWER-LABEL: llvm.func @tsjs_main
// LOWER: llvm.call @tsllvm_rt_realm_get
// LOWER: llvm.call @tsllvm_rt_construct

// KEEP-DAG: define internal {{.*}}@text_encoder_encode(
// KEEP-DAG: define internal {{.*}}@text_encoder_encode_into(
// KEEP-DAG: define internal {{.*}}@tsllvm_simdutf_encode(
// DROP: define {{.*}}@main(
