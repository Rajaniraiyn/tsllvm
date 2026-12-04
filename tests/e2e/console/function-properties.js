// Functions print their own properties, and %o prints the hidden length,
// name and prototype with the constructor cycle, as Node's util.inspect does.
function f() {}
f.extra = 1;
console.log(f);
console.log({ a: { b: { c: { d: f } } } });
console.log("%o", () => {});
console.log("%o", { m() {}, n: function () {} });
const named = function () {};
Object.defineProperty(named, "name", { value: "renamed" });
console.log(named);
console.log("%o", [function h() {}]);
console.log("%o", function n() {});
const o = { n: function () {} };
console.log("%o", o);
