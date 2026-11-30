const time = 1710043200123;
console.log(new Intl.DateTimeFormat("en-US", { dateStyle: "full", timeZone: "UTC" }).format(time));
console.log(new Intl.DateTimeFormat("en-US", { dateStyle: "long" }).format(time));
console.log(new Intl.DateTimeFormat("en-US", { dateStyle: "medium", timeZone: "UTC" }).format(-62198755200000));
console.log(new Intl.DateTimeFormat("en-US", { dateStyle: "short", timeStyle: "short", timeZone: "UTC" }).format(time));
console.log(new Intl.DateTimeFormat("en-US", { dateStyle: "full", timeStyle: "long" }).format(time));
console.log(new Intl.DateTimeFormat("en-US", { timeStyle: "full", timeZone: "UTC" }).format(time));
console.log(new Intl.DateTimeFormat("en-US", { timeStyle: "medium" }).format(time));
console.log(Intl.DateTimeFormat("en-US", { timeStyle: "short", timeZone: "UTC" }).format(time));
