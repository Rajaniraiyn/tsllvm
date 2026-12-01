const date = new Date(0);
console.log(date.toLocaleDateString("de-DE", { timeZone: "UTC" }));

const numberMethod = "toLocale" + "String";
console.log((1234.5)[numberMethod]("de-DE"));

console.log("e\u0301".normalize());
