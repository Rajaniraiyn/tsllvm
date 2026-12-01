// RUN: %tsllvm build %e2e/intl/with-provider/primitive-locale-computed-key.js -O2 --emit=llvm-ir -o - | FileCheck %s --check-prefix=PROVIDERS
// RUN: %tsllvm build %e2e/intl/primitive-locale-own-key.js -O2 --emit=llvm-ir -o - | FileCheck %s --check-prefix=OWN --implicit-check-not=tsllvm_icu_locale_case --implicit-check-not=tsllvm_icu_collator_at_locale --implicit-check-not=tsllvm_icu_number_at_locale

// PROVIDERS-DAG: @tsllvm_icu_locale_case
// PROVIDERS-DAG: @tsllvm_icu_collator_at_locale
// PROVIDERS-DAG: @tsllvm_icu_number_at_locale
// OWN: define {{.*}}@main(

// RUN: %tsllvm build %e2e/intl/with-provider/primitive-locale-opaque-receiver.js -O2 --emit=llvm-ir -o - | FileCheck %s --check-prefix=OPAQUE --implicit-check-not=tsllvm_icu_collator_at_locale --implicit-check-not=tsllvm_icu_number_at_locale
// OPAQUE: @tsllvm_icu_locale_case

// RUN: %tsllvm build %e2e/intl/with-provider/primitive-locale-constructor-alias.js -O2 --emit=llvm-ir -o - | FileCheck %s --check-prefix=ALIASED --implicit-check-not=tsllvm_icu_number_at_locale
// ALIASED-DAG: @tsllvm_icu_locale_case
// ALIASED-DAG: @tsllvm_icu_collator_at_locale
