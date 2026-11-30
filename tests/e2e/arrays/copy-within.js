const source = [1, , 3, 4, 5];
console.log(source.copyWithin(1, 0, -1) === source, source.join("|"), Object.keys(source).join(","));
console.log(source.copyWithin(-5, 2).join("|"), Object.keys(source).join(","));

const trace = [];
const object = new Proxy({ 0: "x", 2: "z", length: 4 }, {
  has(target, key) { trace.push("has " + key); return key in target; },
  get(target, key) { trace.push("get " + key); return target[key]; },
  set(target, key, value) { trace.push("set " + key + "=" + value); target[key] = value; return true; },
  deleteProperty(target, key) { trace.push("delete " + key); return delete target[key]; },
});
const copy = Array.prototype.copyWithin;
const index = name => ({ valueOf() { trace.push(name); return name === "target" ? 1 : 0; } });
console.log(copy.call(object, index("target"), index("start")) === object);
console.log(trace.join(","));

const inherited = Object.create({ 0: "inherited" });
inherited.length = 3;
console.log(copy.call(inherited, 1, 0, 1) === inherited, inherited[1], Object.keys(inherited).join(","));

const boxed = copy.call(true, 0, 0);
console.log(typeof boxed, boxed.valueOf(), copy.length);
try { copy.call("abc", 1, 0); } catch (error) { console.log(error.name); }
try { copy.call(null, 1, 0); } catch (error) { console.log(error.name, error.message); }

Array.prototype.copyWithin = () => "replacement";
console.log(source.copyWithin(0, 0), copy.call(source, 0, 0) === source);
