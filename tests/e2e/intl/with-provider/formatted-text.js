const list = new Intl.ListFormat("en-US");
console.log(JSON.stringify([
  list.format([]),
  list.format([""]),
  list.format(["a\0b", "😀"]),
]));

const relative = new Intl.RelativeTimeFormat("en-US", { numeric: "auto" });
console.log(relative.format(0, "days"), relative.format(1234, "days"));

const date = new Intl.DateTimeFormat("en-US", {
  timeZone: "UTC",
  month: "short",
  day: "numeric",
});
console.log(date.formatRange(0, 172800000), date.formatRange(0, 0));
