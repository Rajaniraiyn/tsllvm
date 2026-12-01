// RUN: %tsllvm build %e2e/text/decoder.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=LOWER
// RUN: %tsllvm build %e2e/text/decoder.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=KEEP --implicit-check-not=tsllvm_simdutf_encode --implicit-check-not=get_active_implementation --implicit-check-not=_ZTVN7simdutf
// RUN: ( ! %tsllvm build "$(dirname %s)/Inputs/text-decoder-label.js" --emit dyn -o - 2>&1 ) | FileCheck %s --check-prefix=REJECT

// LOWER-LABEL: llvm.func @tsjs_main
// LOWER: llvm.call @tsllvm_rt_realm_get
// LOWER: llvm.call @tsllvm_rt_construct

// KEEP-DAG: define internal {{.*}}@text_decoder_decode(
// KEEP-DAG: define internal {{.*}}@tsllvm_simdutf_decode(
// REJECT: not supported yet: TextDecoder labels other than a known UTF-8 label
