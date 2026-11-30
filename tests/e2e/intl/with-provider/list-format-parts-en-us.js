function show(parts) { console.log(JSON.stringify(parts)); }
show(new Intl.ListFormat("en-US").formatToParts());
show(new Intl.ListFormat("en-US").formatToParts([""]));
show(new Intl.ListFormat("en-US").formatToParts(["one"]));
show(new Intl.ListFormat("en-US").formatToParts(["one", "", "two"]));
show(new Intl.ListFormat("en-US").formatToParts(["", ""]));
show(new Intl.ListFormat("en-US", { type: "disjunction", style: "short" }).formatToParts(["A", "B", "C"]));
show(new Intl.ListFormat("en-US", { type: "unit", style: "narrow" }).formatToParts(["😀", "a\0b", "💩"]));
show(new Intl.ListFormat("en-US").formatToParts("a😀"));

function* invalid() {
  try {
    yield "one";
    yield 17;
  } finally {
    console.log("closed list iterator");
  }
}
try {
  new Intl.ListFormat("en-US").formatToParts(invalid());
} catch (error) {
  console.log(error.name, error.message);
}
