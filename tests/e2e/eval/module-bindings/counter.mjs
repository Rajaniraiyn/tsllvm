import { pending as alias } from "./main.mjs";

try {
  eval("alias");
} catch (error) {
  console.log(error.name, error.message);
}
export let value = 2;
export function bump() { value += 1; }
