for (const value of [1n, {big: 123456789012345678901234567890n}, [2n], Object(3n)]) {
  try { JSON.stringify(value); }
  catch (e) { console.log(e.name, e.message); }
}
console.log(JSON.stringify(1n, (_, value) => String(value)));
console.log(JSON.stringify({big: 1n, keep: 2}, (key, value) => key === "big" ? undefined : value));

BigInt.prototype.toJSON = function (key) {
  "use strict";
  return [key, typeof this === "bigint", String(this)];
};
console.log(JSON.stringify(4n), JSON.stringify({wide: 1n << 64n, wrapped: Object(5n)}));
delete BigInt.prototype.toJSON;
try { JSON.stringify(6n, () => 7n); }
catch (e) { console.log(e.name, e.message); }

console.log(JSON.stringify(JSON.parse('{"exact":9007199254740993123}',
  (_, value, context) => context.source ? JSON.rawJSON(context.source) : value)));
