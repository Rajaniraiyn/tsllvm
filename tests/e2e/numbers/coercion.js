console.log(1 == "1", 0 == "", null == undefined, null == 0, undefined == 0, NaN == NaN);
console.log(true == 1, false == "0", "1" == true, null === null, "a" === "a", 0 === -0);
console.log(1 != "2", 1 !== "1", "" == 0, " \t\n" == 0, "0x10" == 16);
console.log(!0, !"", !"0", !null, !NaN, !!"x", !!1);
console.log(typeof 1, typeof "", typeof true, typeof (1 + "2"));
console.log(1 < "2", "a" > 1, null >= 0, undefined < 1, NaN <= NaN, "" <= 0);

const numberLike = { [Symbol.toPrimitive](hint) { console.log(hint); return -0; } };
console.log(Object.is(+numberLike, -0), "ab".charAt(numberLike), new ArrayBuffer(numberLike).byteLength);
const throws = { valueOf() { throw "coercion"; } };
for (const convert of [value => +value, value => "ab".charAt(value)]) {
  try { convert(throws); } catch (e) { console.log(e === "coercion"); }
}
