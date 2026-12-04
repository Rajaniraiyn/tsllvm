import YAML from "yaml";
const text = `
app: survey
version: 1.2
servers:
  - host: a.example
    ports: [80, 443]
  - host: b.example
    ports: [8080]
anchors:
  base: &base { retries: 3, timeout: 1.5 }
  derived: { <<: *base, timeout: 2 }
multiline: |
  line one
  line two
`;
const doc = YAML.parse(text, { merge: true });
console.log(JSON.stringify(doc));
console.log(YAML.stringify({ list: [1, "two", { three: [3] }], nested: { a: null, b: true } }));
const d = YAML.parseDocument("# comment\nkey: value # trailing\n");
d.set("added", [1, 2]);
console.log(String(d));
