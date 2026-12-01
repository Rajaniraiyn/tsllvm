const partial = new Uint8Array([4, 5]);
Object.defineProperty(partial, "length", { value: 4 });
console.log(Array.prototype.join.call(partial, "|"));
console.log(Array.prototype.indexOf.call(partial, undefined),
            Array.prototype.includes.call(partial, undefined));

const buffer = new ArrayBuffer(4, { maxByteLength: 4 });
const view = new Uint8Array(buffer);
view[0] = 7;
view[1] = 9;
const mapped = Array.prototype.map.call(view, (value, index) => {
  if (index === 0) buffer.resize(1);
  return value + 1;
});
console.log(mapped.length, Object.keys(mapped).join("|"), mapped[0]);
