// difftest: tz UTC America/New_York XXX-10:30
console.log((1234567.8915).toLocaleString("en-US"));
console.log((-0).toLocaleString("en-US"));
console.log((9007199254740993n).toLocaleString("en-us"));
console.log("z".localeCompare("ä", "en-US"));
console.log("e\u0301".localeCompare("é", "en-US"));
console.log(`${"a"}`.localeCompare({
  toString() { console.log("coerce comparison"); return "A"; }
}, "en-us"));
console.log(new Date(0).toLocaleString("en-US"));
console.log(new Date(-1).toLocaleDateString("en-US"));
console.log(new Date(1710043200000).toLocaleTimeString("en-us"));
console.log(new Date(NaN).toLocaleString("en-US"));
