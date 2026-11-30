const time = 1730615400123;
console.log(new Date(time).toLocaleString("en-US", { timeZone: "UTC" }));
console.log(new Date(time).toLocaleString("en-US", {
  timeZone: "America/New_York",
  hour: "2-digit",
  minute: "2-digit",
  second: "2-digit",
  fractionalSecondDigits: 3,
  hour12: false,
  timeZoneName: "shortOffset",
}));
console.log(new Date(time).toLocaleDateString("en-US", { hour: "numeric", timeZone: "+05:30" }));
console.log(new Date(time).toLocaleTimeString("en-US", { year: "numeric", timeZone: "UTC", hour12: false }));
console.log(new Date(time).toLocaleDateString("en-US", { dateStyle: "full", timeZone: "UTC" }));
console.log(new Date(time).toLocaleTimeString("en-US", { timeStyle: "long", timeZone: "America/New_York" }));

function extra() {
  console.log("argument");
}
console.log(new Date(NaN).toLocaleString("en-US", { timeZone: "Bad/Zone" }, extra()));
try {
  new Date(time).toLocaleString("en-US", { timeZone: "Bad/Zone" }, extra());
} catch (error) {
  console.log(error.name, error.message);
}
