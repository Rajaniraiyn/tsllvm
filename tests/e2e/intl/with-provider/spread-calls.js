const trace = [];
const args = {
  [Symbol.iterator]() {
    trace.push("iterator");
    let next = 0;
    return {
      next() {
        trace.push(next);
        next += 1;
        if (next === 1) return { value: "en-US" };
        if (next === 2) return {
          value: { get maximumFractionDigits() { trace.push("digits"); return 1; } },
        };
        return { done: true };
      },
    };
  },
};
console.log(Intl.NumberFormat(...args).format(...[1234.56]));
console.log(new Intl.NumberFormat(...args).format(12.34));
console.log(trace.join(","));
console.log(Intl.getCanonicalLocales(...[["iw", "en-us", "he"]]).join(","));
console.log(Intl.supportedValuesOf(...["currency"]).includes("USD"));
console.log(Intl.DateTimeFormat.supportedLocalesOf(...[["de-DE", "en-US"]]).join(","));
console.log(new Intl.Segmenter(...["en-US"]).segment(...["a😊"]).containing(...[1]).segment);

try {
  Intl.Locale(...["en"]);
} catch (error) {
  console.log(error.name, error.message);
}
