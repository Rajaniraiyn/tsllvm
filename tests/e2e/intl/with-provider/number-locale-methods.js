// difftest: locale C de_DE.UTF-8 ar_EG.UTF-8
console.log((1234567.8915).toLocaleString());
console.log((9007199254740993n).toLocaleString(["de-DE"]));
console.log(Intl.NumberFormat().format(-0));
