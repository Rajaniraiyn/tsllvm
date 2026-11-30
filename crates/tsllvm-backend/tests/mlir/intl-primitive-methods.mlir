// RUN: %tsllvm build %e2e/intl/with-provider/primitive-locale-methods.js --emit dyn -o - | FileCheck %s --check-prefix=DYN
// RUN: tmp=$(mktemp -d) && trap 'rm -rf "$tmp"' EXIT && echo 'const { constructor: { prototype: p } } = ""; p["localeCompare"] = () => 24; "a".localeCompare("b", "en-US");' > "$tmp/observable.js" && ( ! %tsllvm build "$tmp/observable.js" --emit dyn -o - 2>&1 ) | FileCheck %s --check-prefix=OBSERVABLE

// DYN: dyn.intl.number_en_us
// DYN: dyn.intl.collator_en_us
// DYN: dyn.intl.date_method_en_us
// OBSERVABLE: String.prototype.localeCompare with an observable prototype
