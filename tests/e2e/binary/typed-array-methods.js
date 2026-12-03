const a = Uint8Array.from([9, 2, 5, 2, 1], (value, index) => value + index);
console.log(a.join(), a.at(-1), a.indexOf(5), a.lastIndexOf(5), a.includes(5));

const bytes = new Int8Array(100);
const innerBytes = bytes.subarray(8, 96);
innerBytes[59] = -128;
console.log(innerBytes.indexOf(-128), innerBytes.indexOf(-128, 60),
            innerBytes.indexOf(128), innerBytes.includes(NaN),
            innerBytes.includes(-128.5), innerBytes.lastIndexOf(-128));
const growable = new ArrayBuffer(96, { maxByteLength: 192 });
const tracking = new Uint8ClampedArray(growable, 8);
tracking[70] = 255;
console.log(tracking.indexOf(255, {
  valueOf() {
    growable.resize(64);
    return 0;
  },
}), tracking.length);

console.log(a.map(x => x * 2).filter(x => x > 10).join());
console.log(a.reduce((sum, x) => sum + x, 0));
console.log(a.findLast(x => x < 6), a.findLastIndex(x => x === 5), a.every(x => x > 0));
console.log(a.toSorted().join(), a.toReversed().join(), a.with(-1, 20).join(), a.join());
const sortCalls = [];
a.sort((left, right) => {
  sortCalls.push(left + ":" + right);
  return left - right;
});
console.log(a.join(), sortCalls.join());
const sub = a.subarray(1, -1);
const copy = a.slice(1, -1);
sub.fill(9, 1);
a.copyWithin(1, 2);
a.set(a.subarray(0, 2), 3);
console.log(a.join(), sub.join(), copy.join());
for (const [key, value] of Uint16Array.of(257, 258).entries()) {
  console.log(key, value);
}
const result = new Float64Array([NaN, 0, -0, 10, -2, NaN]).sort();
console.log(result.join(), Object.is(result[1], -0));
class Sample extends Uint8Array {
  static get [Symbol.species]() { return Float64Array; }
}
const sample = new Sample([8, 5]);
console.log(sample.map(x => x / 2), sample.toReversed().constructor === Sample);
const method = Uint8Array.prototype.map;
Uint8Array.prototype.map = function () { return "replacement"; };
console.log(a.map(), method.call(a, x => x).join());
