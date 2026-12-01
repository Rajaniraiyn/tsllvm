console.log(typeof Date.now() === "number");
console.log(new Intl.NumberFormat("en-US").format(1234.5));
const dateOptions = { timeZone: "UTC" };
console.log(new Intl.DateTimeFormat("en-US", dateOptions).format(0));
console.log(new Intl.DisplayNames("en-US", { type: "language" }).of("es"));
console.log(new Intl.Collator("de-DE").compare("a", "z"));
