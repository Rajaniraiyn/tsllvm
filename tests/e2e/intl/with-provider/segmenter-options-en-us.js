function show(segment) { console.log(JSON.stringify(segment)); }

const mixed = "Hi, 42 👩🏽‍🚀. カナ漢字";
show(new Intl.Segmenter("en-US", { granularity: "word" }).segment(mixed).containing(1));
show(new Intl.Segmenter("en-US", { granularity: "word" }).segment(mixed).containing(2));
show(new Intl.Segmenter("en-US", { granularity: "word" }).segment(mixed).containing(4));
show(new Intl.Segmenter("en-US", { granularity: "word" }).segment(mixed).containing(8));
show(new Intl.Segmenter("en-US", { granularity: "word" }).segment(mixed).containing(17));
show(new Intl.Segmenter("en-US", { granularity: "sentence" }).segment("Hi! Hello? Bye.").containing(3));
show(new Intl.Segmenter("en-US", { granularity: "sentence" }).segment("Hi! Hello? Bye.").containing(5));
show(new Intl.Segmenter("en-US", { granularity: "grapheme" }).segment("a\u0301b").containing(1));

const options = {
  get localeMatcher() { console.log("localeMatcher"); return "lookup"; },
  get granularity() { console.log("granularity"); return "word"; },
};
function text() { console.log("segment argument"); return "hi there"; }
function index() { console.log("containing argument"); return 3; }
show(new Intl.Segmenter("en-US", options).segment(text()).containing(index()));
try {
  new Intl.Segmenter("en-US", { granularity: "invalid" }).segment(text()).containing(index());
} catch (error) {
  console.log(error.name, error.message);
}
try {
  new Intl.Segmenter("en-US", options).segment({
    toString() { throw "segment coercion failed"; },
  }).containing(index());
} catch (error) {
  console.log(error === "segment coercion failed");
}
