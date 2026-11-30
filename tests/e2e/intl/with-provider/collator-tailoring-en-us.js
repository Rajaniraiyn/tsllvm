console.log(new Intl.Collator("en-US", { collation: "emoji" }).compare("✨", "😀"));
console.log(new Intl.Collator("en-US", { collation: "EMOJI", usage: "sort" }).compare("✨", "😀"));
console.log(new Intl.Collator("en-US", { collation: "emoji", usage: "search" }).compare("✨", "😀"));
console.log(new Intl.Collator("en-US", { collation: "pinyin" }).compare("✨", "😀"));
console.log(new Intl.Collator("en-US", { collation: "standard", localeMatcher: "lookup" }).compare("✨", "😀"));
console.log(new Intl.Collator("en-US", { collation: "search" }).compare("✨", "😀"));
console.log(new Intl.Collator("en-US", { usage: "search", sensitivity: "base", ignorePunctuation: true }).compare("Café-au-lait", "cafeaulait"));
console.log(Intl.Collator("en-US", { usage: "search", numeric: true }).compare("item10", "item2"));
