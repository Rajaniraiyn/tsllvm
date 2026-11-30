function subtract(left: -2 | 2, right: number): number {
  return left - right;
}

function result(): number {
  return "8.5" as unknown as number;
}

function mixed(left: string | number, right: number) {
  return left - right;
}

const right: number = 1.5;
const coercion = {
  valueOf() {
    console.log("coerce");
    return 5.5;
  },
};

console.log(subtract(2, right), subtract(coercion as unknown as 2, right));
console.log(result() - right);
console.log((coercion as unknown as number) - right);
console.log(mixed("12", right));
