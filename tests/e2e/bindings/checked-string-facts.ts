function subtract(left: number, right: number): number {
  return left - right;
}

const text = ((value: string): string => value)('12');
const empty = ((value: string): string => value)('');
console.log(text, empty.length, subtract(text as unknown as number, 2));
