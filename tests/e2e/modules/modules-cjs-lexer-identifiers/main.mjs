import * as unicode from "./unicode.cjs";
import * as key from "./escaped-key.cjs";
import * as value from "./escaped-value.cjs";

console.log(Object.keys(unicode).join(","), unicode.first, unicode.℘);
console.log(Object.keys(key).join(","), key.esc, key.default.escaped);
console.log(Object.keys(value).join(","), value.first, value.default.later);
