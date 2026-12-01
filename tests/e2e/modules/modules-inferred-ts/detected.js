import { value } from "./value.ts";

export let current = value;
export function refresh() {
  current = value;
}
