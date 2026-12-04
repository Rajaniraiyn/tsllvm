import { v4, v5, v7, validate, version, parse, stringify, NIL } from "uuid";
const ns = "6ba7b810-9dad-11d1-80b4-00c04fd430c8";
console.log(v5("survey", ns), v5("example.com", v5.DNS));
const id = v4();
console.log(validate(id), version(id), id.length, validate(v7()), version(v7()));
console.log(stringify(parse(ns)) === ns, Array.from(parse(NIL)).length);
