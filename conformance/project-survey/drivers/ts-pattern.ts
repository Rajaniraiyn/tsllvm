import { isMatching, match, P } from "./src/index.ts";

type Shape = { kind: "circle"; r: number } | { kind: "rect"; w: number; h: number };
const area = (s: Shape) =>
  match(s)
    .with({ kind: "circle" }, ({ r }) => Math.round(Math.PI * r * r))
    .with({ kind: "rect", w: P.number.gt(10) }, () => -1)
    .with({ kind: "rect" }, ({ w, h }) => w * h)
    .exhaustive();
console.log(area({ kind: "circle", r: 2 }), area({ kind: "rect", w: 3, h: 4 }), area({ kind: "rect", w: 11, h: 1 }));
const pair = (v: unknown) =>
  match(v)
    .with([P.number, P.string], ([n, s]) => `${n}${s}`)
    .with({ tag: P.select("t") }, ({ t }) => `tag ${String(t)}`)
    .with(P.array(P.number), (xs) => `nums ${xs.length}`)
    .otherwise(() => "no");
console.log(pair([1, "a"]), pair({ tag: "x" }), pair([1, 2, 3]), pair(null));
console.log(isMatching({ a: P.string }, { a: "x" }), isMatching({ a: P.string }, { a: 1 }));
