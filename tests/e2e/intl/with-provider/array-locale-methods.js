const array = [
  12345.5, null, , "word", undefined, [12500n, 2n],
  { toLocaleString(...args) { return args[0] + "/" + args.length; } },
];
console.log(array.toLocaleString("de-DE", { minimumFractionDigits: 1 }));

const item = {
  toLocaleString(locale, options) {
    return locale + options.mark;
  },
};
console.log([item, , item].toLocaleString("en-US", { mark: "!" }));

const cyclic = [1];
cyclic.push(cyclic, [123456n]);
console.log(cyclic.toLocaleString("en-IN"));
const generic = {
  get length() { console.log("length"); return 2; },
  get 0() { console.log("zero"); return { toString() { return 12; } }; },
  get 1() { console.log("one"); return { toLocaleString() { return undefined; } }; },
};
console.log(Array.prototype.toLocaleString.call(generic, "en-US"));
console.log(Array.prototype.toLocaleString.call("ab", "en-US"));
console.log(Object.prototype.toLocaleString.call({ toString() { return 7; } }));

console.log(new Float64Array([1234.5, -0]).toLocaleString("de-DE"));
console.log(new BigInt64Array([12500n, 3n]).toLocaleString("en-IN"));
const buffer = new ArrayBuffer(2);
const view = new Uint8Array(buffer);
view[0] = 7;
view[1] = 8;
console.log(view.toLocaleString({ get length() { buffer.transfer(); return 0; } }));

function error(run) {
  try { run(); } catch (failure) { console.log(failure.name, failure.message); }
}
error(() => Array.prototype.toLocaleString.call({ length: 2 ** 32 }));
error(() => [{ toLocaleString: 0 }].toLocaleString());
error(() => Object.prototype.toLocaleString.call(null));
error(() => Uint8Array.prototype.toLocaleString.call({}));
error(() => view.toLocaleString());

const saved = Number.prototype.toLocaleString;
Number.prototype.toLocaleString = function (...args) { return this + ":" + args.length; };
console.log(new Uint8Array([5, 8]).toLocaleString());
console.log([15, 2000].toLocaleString(), saved.call(2000, "en-US"));
