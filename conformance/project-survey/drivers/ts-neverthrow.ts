import { err, ok, okAsync, Result, ResultAsync } from "./src/index.ts";

function parse(s: string): Result<number, string> {
  const n = Number(s);
  return Number.isNaN(n) ? err(`bad ${s}`) : ok(n);
}
console.log(parse("4").map((n) => n * 2).unwrapOr(0), parse("x").mapErr((e) => e.toUpperCase()).isErr());
console.log(Result.combine([parse("1"), parse("2")]).isOk(), Result.combine([parse("1"), parse("y")])._unsafeUnwrapErr());
console.log(parse("3").andThen((n) => (n > 2 ? ok(n) : err("small"))).match((v) => `ok ${v}`, (e) => `err ${e}`));
async function main() {
  const r = await ResultAsync.fromPromise(Promise.resolve(3), () => "e").andThen((n) => okAsync(n + 1));
  console.log(r.isOk(), r._unsafeUnwrap());
  const bad = await ResultAsync.fromPromise(Promise.reject(new Error("no")), (e) => (e as Error).message);
  console.log(bad.isErr(), bad._unsafeUnwrapErr());
}
main().then(() => console.log("done"));
