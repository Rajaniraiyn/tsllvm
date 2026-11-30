let total = 10;
console.log("init");

export function add(value: number): number {
  total += value;
  return total;
}

export function reset(value: number): void {
  total = value;
}
