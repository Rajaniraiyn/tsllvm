import YAML from "yaml";
const scale = Number(process.argv[2] ?? 1);
let total = 0;
for (let i = 0; i < 400 * scale; i++) {
  const value = { id: i, name: `service-${i}`, ports: [i % 100, 443], env: { A: "x".repeat(i % 20), B: i % 3 === 0 }, list: Array.from({ length: 10 }, (_, j) => ({ j, s: `${i}-${j}` })) };
  const text = YAML.stringify(value);
  const back = YAML.parse(text);
  total += text.length + back.list.length;
}
console.log("roundtrips", 400 * scale, total);
