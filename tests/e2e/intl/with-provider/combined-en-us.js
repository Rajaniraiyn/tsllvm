console.log(new Intl.NumberFormat("en-US").format(12345.5));
console.log(new Intl.Collator("en-US").compare("x", "y"));
console.log(new Intl.DateTimeFormat("en-US").format(8640000000));
console.log(Intl.getCanonicalLocales(["en-us", "EN-US"]));
