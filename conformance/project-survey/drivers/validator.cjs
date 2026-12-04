const validator = require("validator");
const checks = [
  ["isEmail", "ada@example.com"], ["isEmail", "bad@"], ["isURL", "https://example.com/a?b=1"], ["isIP", "192.168.1.300"],
  ["isUUID", "6ba7b810-9dad-11d1-80b4-00c04fd430c8"], ["isISO8601", "2024-02-29T12:00:00Z"], ["isCreditCard", "4111111111111111"],
  ["isJSON", '{"a":1}'], ["isAlphanumeric", "abc123"], ["isMobilePhone", "+14155552671"], ["isSlug", "a-b-c"], ["isHexColor", "#ff00ff"],
];
for (const [fn, value] of checks) console.log(fn, value, validator[fn](value));
console.log(validator.escape("<a href='x'>&</a>"), validator.normalizeEmail("Ada.Lovelace+tag@Gmail.com"), validator.trim("  x  "));
