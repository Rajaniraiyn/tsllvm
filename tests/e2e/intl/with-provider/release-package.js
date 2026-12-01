console.log(Number.isInteger(Date.now()));
console.log(new Intl.NumberFormat("en-US").format(1234.5));
console.log(new Intl.DateTimeFormat("en-US", { timeZone: "UTC" }).format(0));
console.log(new Intl.DisplayNames("en-US", { type: "language" }).of("es"));
console.log(new Intl.Collator("de-DE").compare("a", "z"));
