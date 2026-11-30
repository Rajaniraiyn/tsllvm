// Regressions from the M1 adversarial review.
done: if (true) { console.log("labeled if"); break done; }
a: b: { console.log("chained labels"); break a; }
outer: for (let i = 0; i < 3; i++) {
  inner: if (i === 1) { break inner; }
  if (i === 2) break outer;
  console.log("i", i);
}

console.log(dup());
function dup() { return 1; }
function dup() { return 2; }

function twice(a, a) { return a; }
console.log(twice(1, 2), twice(1));

console.log(+"42\0junk", +"Infinity\0junk", +"\0", +"0x100000000000008000000000001" === 2 ** 104);
console.log(+"0x1fffffffffffff", +"0x20000000000001", +"0x20000000000003");
console.log(0.000000059604644775390625, "" + 0.000000059604644775390625);
console.log(2 ** -30, 2 ** -60, 2 ** 70, 2 ** 100, 2 ** -1074, 2 ** 1023, 9007199254740993);

console.log(typeof (noSuchBinding), typeof ((noSuchBinding)));
function three() { return 3; }
console.log((three)(), typeof (three));

console.log("%o|%O|%j", "😀", "\ud800", "😀");
console.log("%s\ude00", "\ud83d");
console.log("%o", "\u0080");
console.log("%o", "'\"${x}");
console.log("%o", "'\"`");
console.log("%o", "it's");
console.log("%o", "\x0b\x7f\x1b");
console.log("%j", "\ud800x\udc00");
console.log("%f", "0.000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000001e512");
console.log("%i %i %i", "0x1F", "  -12.9e3", "abc");
