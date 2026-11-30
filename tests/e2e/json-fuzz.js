// Deterministic structured generation. difftest compares this entire trace with Node.
let seed = 0x52c3a79d;
function pick(n) {
  seed = (seed * 1664525 + 1013904223) >>> 0;
  return (seed >>> 8) % n;
}
const keys = ["0", "12", "4294967295", "4294967294", "", "a", "\ud800", "line\n", "__proto__"];
const scales = [1e-25, 1e-10, 1e-7, 1e-6, 1, 1e6, 1e21, 1e24];
const strings = ["", "plain", "\\\"\u0000", "\ud800", "😀", "\udfff", "é\u2028"];
function generate(depth) {
  switch (pick(depth ? 10 : 8)) {
    case 0: return null;
    case 1: return pick(2) === 1;
    case 2: return pick(1000) * scales[pick(scales.length)];
    case 3: return strings[pick(strings.length)];
    case 4: return undefined;
    case 5: return -0;
    case 6: return pick(2) ? Infinity : -Infinity;
    case 7: return pick(0x100000) / 13;
    case 8: {
      const result = [];
      const n = pick(6);
      for (let i = 0; i < n; i++) result.push(generate(depth - 1));
      return result;
    }
    default: {
      const result = {};
      const n = pick(6);
      for (let i = 0; i < n; i++) {
        Object.defineProperty(result, keys[pick(keys.length)], {
          value: generate(depth - 1), writable: true, enumerable: true, configurable: true,
        });
      }
      return result;
    }
  }
}
function replace(key, value) {
  if (key === "12") return undefined;
  if (typeof value === "number" && value < 0) return String(value);
  return value;
}
function revive(key, value, ctx) {
  if (key === "a") return undefined;
  if (typeof value === "number" && key === "0") return ctx.source;
  return value;
}
const gaps = [undefined, 0, 2, 12, -8, " ", "123456789😀Z", new String("\t"), new Number(3.9)];
const replacers = [undefined, replace, ["12", "a", "4294967294", new String("__proto__"), 0, "", "a"]];
for (let i = 0; i < 240; i++) {
  const value = generate(4);
  const replacer = replacers[pick(replacers.length)];
  const gap = gaps[pick(gaps.length)];
  const text = JSON.stringify(value);
  console.log(JSON.stringify(JSON.stringify(value, replacer, gap)));
  if (text !== undefined) {
    console.log(JSON.stringify(JSON.parse(text, revive)));
    const at = pick(text.length);
    const corrupted = text.slice(0, at) + "!" + text.slice(at + 1);
    try { console.log(JSON.stringify(JSON.parse(corrupted))); }
    catch (e) { console.log(e.name, e.message); }
  }
}
