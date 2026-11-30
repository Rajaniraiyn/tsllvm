console.log(new Intl.Collator("en-US", { numeric: true }).compare("file2", "file10"));
console.log(new Intl.Collator("en-US", { numeric: false }).compare("file2", "file10"));
console.log(new Intl.Collator("en-US", { ignorePunctuation: true }).compare("co-op", "coop"));
console.log(new Intl.Collator("en-US", { ignorePunctuation: false }).compare("co-op", "coop"));
console.log(Intl.Collator("en-US", { sensitivity: "base" }).compare("á", "A"));
console.log(new Intl.Collator("en-US", { sensitivity: "case" }).compare("á", "A"));
console.log(new Intl.Collator("en-US", { sensitivity: "accent" }).compare("á", "A"));
console.log(new Intl.Collator("en-US", { sensitivity: "variant", caseFirst: "upper" }).compare("a", "A"));
console.log(new Intl.Collator("en-US", { usage: "sort", caseFirst: "lower" }).compare("a", "A"));
