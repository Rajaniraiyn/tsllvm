function operands() {
  console.log("format arguments");
  return ["one", "two", "three"];
}

const options = {
  get style() {
    console.log("style");
    return { toString() { console.log("style string"); return "short"; } };
  },
  get type() { console.log("type"); return "disjunction"; },
  get localeMatcher() { console.log("matcher"); return "lookup"; },
};

function extra() { console.log("extra constructor argument"); }
console.log(new Intl.ListFormat("en-US", options, extra()).format(operands()));
console.log(new Intl.ListFormat("en-US", { type: "unit", style: "narrow" }).format(operands()));
console.log(new Intl.ListFormat("en-US", { style: "narrow" }).format("abc"));
console.log(new Intl.ListFormat("en-US", undefined).format(["one", "two"]));
for (const value of [null, { type: "invalid" }, { localeMatcher: "invalid" }, { style: "invalid" }]) {
  try {
    new Intl.ListFormat("en-US", value).format(operands());
  } catch (error) {
    console.log(error.name, error.message);
  }
}
