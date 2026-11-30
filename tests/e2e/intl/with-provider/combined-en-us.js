console.log(new Intl.NumberFormat("en-US").format(12345.5));
console.log(new Intl.Collator("en-US").compare("x", "y"));
console.log(Intl.getCanonicalLocales(["en-us", "EN-US"]));
