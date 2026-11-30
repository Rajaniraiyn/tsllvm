for (const [type, code] of [
  ["language", "fr-CA"], ["language", "sh-RS"], ["language", "en-u-ca-gregory"],
  ["region", "US"], ["region", "us"], ["region", "001"], ["region", "US\0"],
  ["script", "Latn"], ["script", "latn"], ["currency", "usd"], ["currency", "FOO"],
  ["calendar", "gregory"], ["calendar", "GREGORY"], ["calendar", "ethioaa"],
  ["dateTimeField", "weekOfYear"], ["dateTimeField", "timeZoneName"],
]) {
  for (const style of ["long", "short", "narrow"]) {
    for (const fallback of ["code", "none"]) {
      try {
        console.log(new Intl.DisplayNames("en-US", { type, style, fallback }).of(code));
      } catch (error) {
        console.log(error.name, error.message);
      }
    }
  }
}
console.log(new Intl.DisplayNames("en-us", {
  get localeMatcher() { console.log("localeMatcher"); return "lookup"; },
  get style() { console.log("style"); return "short"; },
  get type() { console.log("type"); return "language"; },
  get fallback() { console.log("fallback"); return "none"; },
  get languageDisplay() { console.log("languageDisplay"); return "standard"; },
}).of({ toString() { console.log("coerce code"); return "fr-CA"; } },
      console.log("extra argument")));
for (const options of [undefined, {}, null, { style: "wide" }, { type: "unknown" },
  { type: "script", languageDisplay: "wrong" }, { type: Symbol() }]) {
  try {
    new Intl.DisplayNames("en-US", options).of(console.log("unexpected argument"));
  } catch (error) {
    console.log(error.name, error.message);
  }
}
