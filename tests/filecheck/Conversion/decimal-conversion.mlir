// RUN: %tsllvm build %e2e/numbers/decimal-conversion.js --emit=llvm-ir -O0 -o - | FileCheck %s --check-prefix=PARSER
// RUN: %tsllvm build %e2e/numbers/decimal-coercion.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=COERCION --implicit-check-not=tsllvm_decimal_from_chars --implicit-check-not=power_of_five_128
// RUN: %tsllvm build %e2e/console/console_native.js --emit=llvm-ir -O2 -o - | FileCheck %s --check-prefix=COERCION --implicit-check-not=tsllvm_decimal_from_chars --implicit-check-not=power_of_five_128
// RUN: TSLLVM_TEST_FULL_LTO=1 node scripts/difftest.ts --tsllvm %tsllvm %e2e/numbers/decimal-conversion.js %e2e/numbers/decimal-coercion.js
// RUN: %tsllvm build %e2e/numbers/decimal-conversion.js --emit=llvm-ir -O2 -Xllvm -tsllvm-decimal-parser=scalar -o - | FileCheck %s --check-prefix=COERCION --implicit-check-not=tsllvm_decimal_from_chars --implicit-check-not=power_of_five_128
// RUN: %tsllvm build %e2e/numbers/decimal-conversion.js -v --emit=llvm-ir -O2 -Xllvm -tsllvm-decimal-parser=scalar -o - 2>&1 >/dev/null | FileCheck %s --check-prefix=POLICY
// RUN: %tsllvm build %e2e/numbers/decimal-coercion.js --emit=llvm-ir -O0 -Xllvm -tsllvm-decimal-parser=fast-float -o - | FileCheck %s --check-prefix=PARSER
// RUN: tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT; node %e2e/numbers/decimal-conversion.js > "$tmp/oracle" && for encoding in nanbox jsc; do %tsllvm run %e2e/numbers/decimal-conversion.js --runtime-link=bitcode -C "value-encoding=$encoding" -Xllvm -tsllvm-decimal-parser=scalar > "$tmp/native" && cmp "$tmp/oracle" "$tmp/native" || exit 1; done

// PARSER: call {{.*}}@tsllvm_decimal_from_chars(
// COERCION: call {{.*}}@strtod(
// POLICY: tsllvm: decimal parser site {{.*}} requests scalar (forced)
// POLICY: tsllvm: decimal parser uses scalar (provider not requested)
