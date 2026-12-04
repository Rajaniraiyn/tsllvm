import { z } from "./src/index.ts";

const User = z.object({
  name: z.string().min(2),
  age: z.number().int().positive(),
  email: z.string().email().optional(),
  tags: z.array(z.enum(["admin", "user"])).default([]),
});
type User = z.infer<typeof User>;
const user: User = User.parse({ name: "Ada", age: 36 });
console.log(JSON.stringify(user));
const bad = User.safeParse({ name: "A", age: -1, email: "nope", tags: ["root"] });
console.log(bad.success, bad.success ? "" : bad.error.issues.map((i) => `${i.path.join(".")}:${i.code}`).join(" "));
const Shape = z.discriminatedUnion("kind", [z.object({ kind: z.literal("circle"), r: z.number() }), z.object({ kind: z.literal("sq"), s: z.number() })]);
console.log(JSON.stringify(Shape.parse({ kind: "sq", s: 2 })), Shape.safeParse({ kind: "tri" }).success);
console.log(z.coerce.number().parse("42"), z.string().transform((s) => s.toUpperCase()).parse("hi"));
