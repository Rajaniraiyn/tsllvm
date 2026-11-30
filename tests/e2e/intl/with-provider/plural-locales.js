const trace = [];
const options = {
  get localeMatcher() { trace.push("matcher"); return "lookup"; },
  get type() { trace.push("type"); return "cardinal"; },
  get notation() { trace.push("notation"); return "standard"; },
  get compactDisplay() { trace.push("compact"); return "long"; },
  get minimumFractionDigits() {
    trace.push("min");
    return { valueOf() { trace.push("coerce"); return 2; } };
  },
  get maximumFractionDigits() { trace.push("max"); return 2; },
  get roundingIncrement() { trace.push("increment"); return 5; },
};
function input() { trace.push("input"); return 1; }
console.log(new Intl.PluralRules(["zxx", "ru-RU"], options).select(input()));
console.log(trace.join(","));
console.log(new Intl.PluralRules("fr-FR").select(0));
console.log(new Intl.PluralRules("pt-PT").select(0), new Intl.PluralRules("pt-BR").select(0));
console.log(new Intl.PluralRules("ar-EG").select(2), new Intl.PluralRules("ar-EG").select(13));
const ordinal = { type: "ordinal" };
console.log(new Intl.PluralRules("en-GB", ordinal).select(23));
const compact = { notation: "compact", compactDisplay: "long" };
console.log(new Intl.PluralRules("fr-FR", compact).select(1000000));
console.log(JSON.stringify(Intl.PluralRules.supportedLocalesOf(["fr-FR", "pt-PT", "zxx", "fr-fr"])));
try {
  new Intl.PluralRules("ar-EG").select(1n);
} catch (error) {
  console.log(error.name, error.message);
}
