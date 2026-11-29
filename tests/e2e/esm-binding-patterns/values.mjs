export let { nested: { count }, ...remaining } = { nested: { count: 2 }, label: "kept" };

export function update() {
  ({ count } = { count: count + 1 });
}
