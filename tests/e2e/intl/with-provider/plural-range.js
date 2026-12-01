console.log(new Intl.PluralRules("sl-SI").selectRange(3, 4));
console.log(new Intl.PluralRules("en").selectRange(Infinity, Infinity));
const trace = [];
const start = { valueOf() { trace.push("start"); return NaN; } };
const end = { valueOf() { trace.push("end"); return 1; } };
try { new Intl.PluralRules("en-US").selectRange(start, undefined); }
catch (error) { console.log(error.name, error.message); }
console.log(trace.join(","));
try { new Intl.PluralRules("en-US").selectRange(start, end); }
catch (error) { console.log(error.name, error.message); }
console.log(trace.join(","));

try {
  new Intl.PluralRules("en-US").selectRange({
    valueOf() { throw "start coercion failed"; },
  }, end);
} catch (error) {
  console.log(error === "start coercion failed", trace.join(","));
}
