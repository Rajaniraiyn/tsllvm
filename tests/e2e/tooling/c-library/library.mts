const pattern = ["x", "+"].join("");
if (!new RegExp(pattern).test("xxx")) throw new Error("matcher failed");

let total = 10;
console.log("init");

export function add(value: number): number {
  total += value;
  return total;
}

export function reset(value: number): void {
  total = value;
}
