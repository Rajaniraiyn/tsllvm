const a = Symbol("x");
const b = Symbol("x");
const global = Symbol.for("x");
const absent = Symbol();
console.log(typeof a, a === b, a === global, global === Symbol.for("x"));
console.log(Symbol.keyFor(global), Symbol.keyFor(a), absent.description, Symbol("").description === "");
console.log(String(a), a.toString(), a.description, Boolean(a), Object(a).valueOf() === a);
console.log(Symbol.iterator.description, Symbol.dispose.description);
const obj = { [a]: 1, [b]: 2, x: 3, [Symbol.toStringTag]: "Test" };
console.log(obj[a], obj[b], obj.x, a in obj, String(obj));
console.log(Object.hasOwn(obj, b), Object.getOwnPropertyDescriptor(obj, a).enumerable);
console.log(Object.assign({}, obj)[b], delete obj[a], a in obj, b in obj);
for (const key in obj) console.log(key);
const convertible = { [Symbol.toPrimitive](hint) { return hint === "number" ? 7 : "string:" + hint; } };
console.log(Number(convertible), String(convertible), convertible + "!");
const keyObject = { [Symbol.toPrimitive]() { return b; } };
console.log(obj[keyObject]);
console.log(2 instanceof { [Symbol.hasInstance](value) { return value === 2; } });
try { Number(a); } catch (error) { console.log(error.name, error.message); }
try { new Symbol("x"); } catch (error) { console.log(error.name); }
console.log("%s %d %i %f %j", a, a, a, a, a);
console.log({ [b]: "value" });
const rhs = { valueOf() { console.log("right coercion"); return 1; } };
try { a - rhs; } catch (error) { console.log(error.name); }
try { a < rhs; } catch (error) { console.log(error.name); }
