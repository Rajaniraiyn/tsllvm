const stringify = require("fast-json-stable-stringify");
const metadata = require("fast-json-stable-stringify/package.json");
const same = require("./node_modules/fast-json-stable-stringify");
console.log(stringify === same);
console.log(stringify({
  version: metadata.version,
  name: metadata.name,
  records: [{ date: "2026-11-29", ID: 7 }, { date: "2026-11-30", ID: 8 }],
}));
