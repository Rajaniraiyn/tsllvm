for (const value of [1, 2, 3, 4, 11, 12, 13, 21, 22, 23, NaN, Infinity]) {
  console.log(new Intl.PluralRules("en-US", { type: "ordinal" }).select(value));
}
console.log(new Intl.PluralRules("en-US", { minimumFractionDigits: 2 }).select(1));
console.log(new Intl.PluralRules("en-US", { minimumFractionDigits: 2, trailingZeroDisplay: "stripIfInteger" }).select(1));
console.log(new Intl.PluralRules("en-US", { minimumSignificantDigits: 3 }).select(1));
console.log(new Intl.PluralRules("en-US", { maximumSignificantDigits: 1 }).select(1.4));
console.log(new Intl.PluralRules("en-US", { maximumFractionDigits: 0, roundingMode: "halfCeil" }).select(0.5));
console.log(new Intl.PluralRules("en-US", { maximumFractionDigits: 0, roundingMode: "halfCeil" }).select(-0.5));
console.log(new Intl.PluralRules("en-US", { maximumFractionDigits: 0, roundingMode: "halfFloor" }).select(-0.5));
console.log(new Intl.PluralRules("en-US", { maximumFractionDigits: 0, roundingMode: "halfEven" }).select(0.5));
console.log(new Intl.PluralRules("en-US", { minimumIntegerDigits: 3, maximumFractionDigits: 100 }).select(1));
