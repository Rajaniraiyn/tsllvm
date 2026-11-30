function arrayDifference(values: readonly number[], index: number, offset: number) {
  return values[index] - offset;
}

function vector(values: Float64Array, index: number) {
  return values[index];
}

const numbers: number[] = [2, 4.5, 6];
console.log(arrayDifference(numbers, -0, 1));
numbers[0] = "8" as unknown as number;
console.log(arrayDifference(numbers, 0, 1));
delete numbers[1];
Array.prototype[1] = 11;
const inherited = arrayDifference(numbers, 1, 2);
delete Array.prototype[1];
console.log(inherited);
console.log(arrayDifference("8" as unknown as number[], 0, 2));

const key = {
  toString() {
    console.log("key");
    return "2";
  },
};
console.log(arrayDifference(numbers, key as unknown as number, 1));

const buffer = new ArrayBuffer(16, { maxByteLength: 32 });
const values = new Float64Array(buffer);
values[0] = -0;
values[1] = NaN;
console.log(vector(values, -0), vector(values, 1));
console.log(vector(values, "-0" as unknown as number), vector(values, 0.5));
buffer.resize(0);
console.log(vector(values, 0));
console.log(vector(new Uint8Array([255]) as unknown as Float64Array, 0));
console.log(vector({ get 0() { return "other"; } } as unknown as Float64Array, 0));

const tuple = [6, 4] as const;
console.log(tuple[0]);
