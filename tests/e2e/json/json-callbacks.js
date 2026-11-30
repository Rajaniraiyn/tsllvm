const value = JSON.parse('{"2":1.20e+0,"x":0,"x":2.00,"a":[3,4],"d":5}', function (key, val, ctx) {
  console.log(key, ctx.source, this[key] === val);
  if (key === "x") {
    this.d = 9;
    this.a[1] = 7;
    return undefined;
  }
  if (key === "0") {
    Object.defineProperty(this, "0", {value: 3, configurable: false, writable: false});
    return 42;
  }
  return val;
});
console.log(JSON.stringify(value));
console.log(JSON.parse("  1.234e2 ", (_, val, ctx) => ctx.source));
console.log(JSON.parse('{"x":1,"a":{"q":2}}', function (key, val, ctx) {
  if (key === "x") this.a = {q: 2};
  if (key === "q") console.log(ctx.source);
  return val;
}).a.q);
try { JSON.parse('{"x":1}', () => { throw "reviver threw"; }); }
catch (e) { console.log(typeof e, e === "reviver threw"); }

const input = {
  a: 1,
  toJSON(key) { return {a: this.a, key, skip: 3}; },
};
console.log(JSON.stringify(input, function (key, val) {
  console.log(key, key === "" ? this[key] === input : this[key] === val);
  return key === "skip" ? undefined : val;
}, new Number(2)));
console.log(JSON.stringify({a: 1, b: 2, 4: 4, child: {a: 6}}, [
  new String("b"), 4, new Number(4), "child", "a", "b",
], new String("123456789😀Z")));
const inherited = Object.create({b: 2});
Object.defineProperty(inherited, "a", {value: 1});
console.log(JSON.stringify(inherited), JSON.stringify(inherited, ["b", "a"]));
console.log(JSON.stringify([undefined, Symbol(), , () => 1, new Boolean(false)]));
console.log(JSON.stringify(Symbol("omit")), JSON.stringify(() => 1));
const boxed = new Number(3);
boxed.valueOf = () => 8;
console.log(JSON.stringify(boxed));

const cycle = {a: []};
cycle.a.push({back: cycle});
try { JSON.stringify(cycle); } catch (e) { console.log(e.name, e.message); }
const child = {x: 1};
console.log(JSON.stringify({a: child, b: child}));

const changing = {
  get first() { delete this.second; this.third = 3; return 1; },
  second: 2,
};
console.log(JSON.stringify(changing));
try { JSON.stringify({get x() { throw "getter threw"; }}); }
catch (e) { console.log(typeof e, e === "getter threw"); }

const bytes = new Uint8Array([7, 8]);
console.log(JSON.stringify(JSON.parse('{"left":0,"right":0}', function (key, val) {
  if (key === "left") this.right = bytes;
  if (key === "0") return 300;
  if (key === "1") return undefined;
  return val;
})), bytes[0], bytes[1]);

const big = new BigInt64Array([1n]);
try {
  JSON.parse('{"left":0,"right":0}', function (key, val) {
    if (key === "left") this.right = big;
    if (key === "0") return 2;
    return val;
  });
} catch (e) {
  console.log(e.name, big[0]);
}

const map = new Map([["n", 4.75]]);
const set = new Set([1]);
map.extra = new Uint8Array([7, 8]);
function replace(key, value) {
  if (value === map) return {n: Math.trunc(map.get("n")), bytes: map.extra};
  if (value === set) return set.size;
  return value;
}
console.log(JSON.stringify({map, set}, replace));

const longReplacement = "😀\ud800\n".repeat(40);
const replaced = "xa".replace(/a/, longReplacement);
console.log(replaced.length, JSON.parse(JSON.stringify(replaced)) === replaced);
