const locales = ["EN-us", "iw"];
console.log(Intl.getCanonicalLocales(locales));

const NumberFormat = Intl.NumberFormat;
console.log(new NumberFormat("en-US").format(1234));

const Segmenter = Intl.Segmenter;
console.log(new Segmenter("en-US").segment("ab").containing(0).segment);
