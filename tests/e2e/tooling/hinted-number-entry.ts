function affine(x: number, offset: number): number {
  return x * 2 + offset;
}

const ratio = (x: number, y: number): number => x / y * 1;
const apply = affine;
const unusual = {
  valueOf() {
    console.log("valueOf");
    return 3.5;
  },
};

console.log(affine(3.5, 2), apply(unusual as unknown as number, 2));
console.log(affine(3.5, "!" as unknown as number));
console.log(ratio(-0, 2), ratio(1, 0), ratio(0, 0));
console.log(affine(3.5, undefined as unknown as number));
