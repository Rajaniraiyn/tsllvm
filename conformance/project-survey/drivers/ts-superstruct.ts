import { array, assert, create, defaulted, is, number, object, optional, refine, string, StructError, union, literal, validate } from "./src/index.ts";

const Email = refine(string(), "email", (v) => v.includes("@"));
const User = object({
  id: number(),
  email: Email,
  name: optional(string()),
  role: defaulted(union([literal("admin"), literal("user")]), "user"),
  tags: array(string()),
});
console.log(is({ id: 1, email: "a@b", tags: [], role: "admin" }, User));
console.log(JSON.stringify(create({ id: 2, email: "c@d", tags: ["x"] }, User)));
const [error] = validate({ id: "3", email: "nope", tags: [1] }, User);
console.log(error instanceof StructError, error?.failures().map((f) => `${f.path.join(".")}:${f.refinement ?? f.type}`).join(" "));
try {
  assert({ id: 1 }, User);
} catch (e) {
  console.log((e as Error).message);
}
