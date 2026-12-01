const view = new Uint8Array([7, 8]);
const prototype = {
  "0": "shadowed",
  "2": "outside",
  "-0": "negative zero",
  "1.25": "fraction",
  NaN: "not a number",
  "01": "named",
};
Object.setPrototypeOf(view, prototype);

const child = Object.create(view);
for (const key of ["0", "2", "-0", "1.25", "NaN", "01"]) {
  console.log(key, Reflect.get(child, key), key in child, Object.hasOwn(view, key));
}
