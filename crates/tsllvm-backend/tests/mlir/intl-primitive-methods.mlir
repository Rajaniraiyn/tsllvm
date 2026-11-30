// RUN: %tsllvm build %e2e/intl/with-provider/primitive-locale-methods.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: ( ! %tsllvm build "$(dirname %s)/Conversion/Inputs/intl-observable-prototype.js" --emit dyn -o - 2>&1 ) | FileCheck %s --check-prefix=OBSERVABLE

// DYN: dyn.intl.number_en_us
// DYN: dyn.intl.collator_en_us
// DYN: dyn.intl.date_method_en_us
// OBSERVABLE: String.prototype.localeCompare with an observable prototype
