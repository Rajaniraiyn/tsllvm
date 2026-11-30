const instant = Date.UTC(2024, 2, 10, 7, 15);
console.log(new Intl.DateTimeFormat("en-US", { timeStyle: "full", timeZone: "America/New_York" }).format(instant));
console.log(new Intl.DateTimeFormat("en-US", { timeStyle: "long", timeZone: "america/new_york" }).format(instant - 3600000));
console.log(new Intl.DateTimeFormat("en-US", { hour: "numeric", minute: "2-digit", timeZoneName: "longOffset", timeZone: "Asia/Kathmandu" }).format(0));
console.log(new Intl.DateTimeFormat("en-US", { timeStyle: "full", timeZone: "uS/pAcIfIc" }).format(0));
console.log(new Intl.DateTimeFormat("en-US", { timeStyle: "full", timeZone: "-05:30" }).format(0));
console.log(new Intl.DateTimeFormat("en-US", { timeStyle: "full", timeZone: "−0530" }).format(0));
console.log(new Intl.DateTimeFormat("en-US", { timeStyle: "full", timeZone: "+23" }).format(0));
console.log(new Intl.DateTimeFormat("en-US", { timeStyle: "full", timeZone: "+00" }).format(0));
console.log(new Intl.DateTimeFormat("en-US", { timeStyle: "full", timeZone: "GMT+0" }).format(0));
try {
  new Intl.DateTimeFormat("en-US", { timeZone: "Etc/Unknown" }).format(console.log("unexpected argument"));
} catch (error) {
  console.log(error.name, error.message);
}
try {
  new Intl.DateTimeFormat("en-US", { timeZone: "+24:00" }).format(0);
} catch (error) {
  console.log(error.name, error.message);
}
try {
  new Intl.DateTimeFormat("en-US", { timeZone: "Factory" }).format(0);
} catch (error) {
  console.log(error.name, error.message);
}
try {
  new Intl.DateTimeFormat("en-US", { timeZone: "a\0\ud800b" }).format(0);
} catch (error) {
  console.log(error.name, JSON.stringify(error.message));
}
