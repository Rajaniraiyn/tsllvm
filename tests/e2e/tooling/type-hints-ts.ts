function difference(left: number, right: number): number {
  return left - right;
}

const intLike = 2;
const enabled = true;
const text = "5.5";
const wrapped = difference;
console.log(wrapped(7.5, intLike), difference(text as unknown as number, enabled as unknown as number));
