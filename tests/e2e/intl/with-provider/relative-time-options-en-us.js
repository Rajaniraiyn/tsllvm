console.log(new Intl.RelativeTimeFormat("en-US", { numeric: "auto" }).format(-1, "day"));
console.log(new Intl.RelativeTimeFormat("en-US", { numeric: "auto" }).format(0, "seconds"));
console.log(new Intl.RelativeTimeFormat("en-US", { numeric: "auto", style: "short" }).format(1, "months"));
console.log(new Intl.RelativeTimeFormat("en-US", { numeric: "auto", style: "narrow" }).format(-1.5, "hours"));
console.log(new Intl.RelativeTimeFormat("en-US", { style: "short" }).format(-0, "minute"));
console.log(new Intl.RelativeTimeFormat("en-US", { style: "narrow", numeric: "always", localeMatcher: "lookup" }).format(1234.567, "weeks"));
console.log(new Intl.RelativeTimeFormat("en-US", { style: "long", numeric: "auto" }).format(-0, "days"));
