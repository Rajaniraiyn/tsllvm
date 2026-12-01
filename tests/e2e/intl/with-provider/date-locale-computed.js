// difftest: tz UTC
const date = new Date(Date.UTC(2024, 3, 9, 16, 5, 6));
const method = ["to", "Locale", "String"].join("");
console.log(date[method]("de-DE", { dateStyle: "long", timeStyle: "short" }));
console.log(Reflect.get(date, method).call(date, "ja-JP", { dateStyle: "long" }));
