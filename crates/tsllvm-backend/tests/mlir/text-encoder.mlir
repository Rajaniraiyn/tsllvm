// RUN: %tsllvm build %e2e/text/encoder.js --emit=mlir-llvm -o - | FileCheck %s --check-prefix=LOWER
// RUN: %tsllvm build %e2e/text/encoder.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=KEEP --implicit-check-not=get_active_implementation --implicit-check-not=_ZTVN7simdutf --implicit-check-not=convert_utf8_to_utf16
// RUN: %tsllvm build %e2e/console/console_hello.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=DROP --implicit-check-not=simdutf --implicit-check-not=text_encoder
// RUN: if [ "$(uname -s)" = Linux ]; then work=$(mktemp -d); trap 'rm -rf "$work"' EXIT; env -u TSLLVM_CC %tsllvm build %e2e/text/encoder.js -O2 --runtime-link=precompiled -v -o "$work/program" 2>&1 | FileCheck %s --check-prefix=PRECOMPILED && node %e2e/text/encoder.js > "$work/expected" && "$work/program" > "$work/actual" && cmp "$work/expected" "$work/actual"; fi

// LOWER-LABEL: llvm.func @tsjs_main
// LOWER: llvm.call @tsllvm_rt_realm_get
// LOWER: llvm.call @tsllvm_rt_construct

// KEEP-DAG: define internal {{.*}}@text_encoder_encode(
// KEEP-DAG: define internal {{.*}}@text_encoder_encode_into(
// KEEP-DAG: define internal {{.*}}@tsllvm_simdutf_encode(
// DROP: define {{.*}}@main(
// PRECOMPILED: runtime.o
