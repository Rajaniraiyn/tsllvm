// console.dir prints util.inspect of its first argument with the options
// object spread over customInspect: false, on stdout and inside groups.
import { dir } from "node:console";
console.dir({ a: { b: { c: { d: 1 } } } });
console.dir({ a: { b: { c: { d: 1 } } } }, { depth: 0 });
console.dir({ a: { b: { c: { d: 1 } } } }, { depth: null });
console.dir("text");
console.dir(42, true);
console.dir([1, 2, 3], { showHidden: true });
console.dir(new Map([[1, { x: [1, 2] }]]));
console.dir({ long: "x".repeat(30), other: "y".repeat(30), more: [1, 2, 3] }, { breakLength: 120 });
console.dir({ nested: { list: [1, 2] } }, { compact: false });
console.dir({ [Symbol.for("nodejs.util.inspect.custom")]() { return "custom"; }, plain: 1 });
console.group("group");
console.dir({ inside: true });
console.groupEnd();
console.dir();
dir({ viaImport: 1 });
