let prefix = "";
let passed = 0;
function describe(name, suite) {
  const previous = prefix;
  prefix = previous + name + " ";
  try {
    suite();
  } finally {
    prefix = previous;
  }
}
function it(name, body) {
  body();
  passed++;
  console.log("ok " + prefix + name);
}
function expect(actual) {
  return {
    toBe(expected) {
      if (!Object.is(actual, expected)) throw new Error("unexpected value");
    },
  };
}

describe("rounding", () => {
  it("preserves negative zero", () => expect(Math.round(-0.1)).toBe(-0));
  describe("positive numbers", () => {
    it("rounds a tie up", () => expect(Math.round(1.5)).toBe(2));
  });
});
console.log(passed + " tests passed");
