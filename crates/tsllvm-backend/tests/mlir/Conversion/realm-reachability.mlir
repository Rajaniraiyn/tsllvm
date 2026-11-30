// RUN: %tsllvm build %e2e/console/realm-console-link.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=NARROW --implicit-check-not=@math_random_call --implicit-check-not=@json_parse --implicit-check-not=@reflect_apply --implicit-check-not=@date_construct --implicit-check-not=@typed_array_construct --implicit-check-not=@collection_constructor --implicit-check-not=@proxy_ --implicit-check-not=@tsllvm_regexp_compile_linked
// RUN: %tsllvm build %e2e/modules/realm-module-console.mjs --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=NARROW --implicit-check-not=@math_random_call
// RUN: %tsllvm build %e2e/console/realm-console-link.js --emit=llvm-ir -O2 -C keep-builtins=all -o - | FileCheck %s --check-prefix=WIDE
// RUN: %tsllvm build %e2e/modules/realm-computed-builtins.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=WIDE
// RUN: %tsllvm build %e2e/modules/realm-named-builtins.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=NAMED --implicit-check-not=@collection_constructor

// NARROW: @native_console_call
// WIDE-DAG: @math_random_call
// WIDE-DAG: @json_parse
// WIDE-DAG: @reflect_apply
// WIDE-DAG: @collection_constructor
// NAMED-DAG: @date_construct
// NAMED-DAG: @construct_Uint8Array
