const target = { x: 1 };
console.log(Reflect.get(target, "x"), Reflect.has(target, "x"));
console.log(Reflect.set(target, "x", 2), target.x);
