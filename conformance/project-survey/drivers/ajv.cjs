const Ajv = require("ajv");
const ajv = new Ajv({ allErrors: true });
const validate = ajv.compile({
  type: "object",
  properties: { name: { type: "string", minLength: 2 }, age: { type: "integer", minimum: 0 }, tags: { type: "array", items: { enum: ["a", "b"] } } },
  required: ["name", "age"],
  additionalProperties: false,
});
console.log(validate({ name: "Ada", age: 3, tags: ["a"] }));
console.log(validate({ name: "A", age: -1, tags: ["c"], extra: 1 }));
console.log(validate.errors.map((e) => `${e.instancePath} ${e.keyword}`).join("; "));
