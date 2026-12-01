const array = [10, , 30];
array.marker = true;
Object.defineProperty(array, "shadowed", { value: true });

const base = { 0: true, 1: true, shadowed: true, inherited: true, last: true };
const parent = Object.create(base);
parent.inherited = true;
parent.marker = true;
parent[Symbol("hidden")] = true;
Object.setPrototypeOf(array, parent);

const keys = [];
for (const key in array) keys.push(key);
console.log(keys.join("|"));
