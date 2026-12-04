import { dump, load } from "js-yaml";
const doc = load(`
name: survey
on: [push, pull_request]
jobs:
  build: { runs-on: ubuntu, steps: [{ run: echo hi }, { uses: x@v1 }] }
date: 2024-02-29
float: 1.5e3
`);
console.log(JSON.stringify(doc));
console.log(dump({ a: [1, { b: "multi\nline" }], c: { d: null }, e: "yes" }, { sortKeys: true }));
try { load("a: [1, 2"); } catch (e) { console.log(e.name, e.reason); }
