import './side.mjs';
export let value = 3;
export const same = 'one binding';
export { value as "a name" };
export default value;
export function bump() {
  value += 4;
}
