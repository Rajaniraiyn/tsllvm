export function add(a: number, b: number): number {
  return a + b;
}
export const magic = 42;
export class Greeter {
  greet(): number {
    return 7;
  }
}
const hidden = 99;
if (import.meta.main) {
  console.log("lib main — should not print on import");
}
