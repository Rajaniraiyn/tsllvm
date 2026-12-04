import * as pako from "pako";
const input = new TextEncoder().encode("survey ".repeat(500) + Array.from({ length: 200 }, (_, i) => i * i).join(","));
const deflated = pako.deflate(input, { level: 6 });
const gz = pako.gzip(input);
const raw = pako.deflateRaw(input);
console.log(input.length, deflated.length, gz.length, raw.length);
console.log(Array.from(deflated.slice(0, 8)).join(","), Array.from(deflated.slice(-4)).join(","));
const back = pako.inflate(deflated);
console.log(back.length, new TextDecoder().decode(back).slice(0, 20), pako.ungzip(gz).length, pako.inflateRaw(raw).length);
try { pako.inflate(new Uint8Array([1, 2, 3])); } catch (e) { console.log("error", String(e.message ?? e)); }
