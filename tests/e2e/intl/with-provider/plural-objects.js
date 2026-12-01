const PluralRules = Intl.PluralRules;
const rules = new PluralRules("sl-SI");
console.log(PluralRules === Intl.PluralRules, rules.select(1), rules.selectRange(1, 2));
console.log(JSON.stringify(rules.resolvedOptions()));
const result = rules.resolvedOptions();
result.pluralCategories.push("modified");
console.log(JSON.stringify(rules.resolvedOptions().pluralCategories));
class Derived extends PluralRules {}
const compact = new Derived("fr-FR", { notation: "compact", compactDisplay: "long" });
console.log(compact instanceof Derived, compact.select(1000000));
console.log(JSON.stringify(compact.resolvedOptions()));
const saved = rules.select;
try { saved.call(new Proxy(rules, {}), 1); }
catch (error) { console.log(error.name, error.message); }
try { PluralRules("en"); }
catch (error) { console.log(error.name, error.message); }
PluralRules.prototype.select = function () { return "replacement"; };
console.log(new Intl.PluralRules("en").select(1), saved.call(rules, 1));
PluralRules.supportedLocalesOf = function () { return ["replacement"]; };
console.log(JSON.stringify(Intl.PluralRules.supportedLocalesOf("sl-SI")));
