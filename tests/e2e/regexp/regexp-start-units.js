// Searches skip starts whose first unit cannot begin a match. The table
// builds its patterns at run time; the literals below compile ahead of time.
const cases = [
  ["b", "", "aaab aab"],
  ["ab|cd", "g", "xxabxcdxab"],
  ["a?b", "g", "xxbxab"],
  ["\\bfoo", "g", "foo xfoo foo"],
  ["(?=x)xy", "", "xxxy"],
  ["(?<!a)b", "g", "abcb"],
  ["k", "giu", "K K k"],
  ["s", "gi", "S ſ s"],
  ["s", "giu", "S ſ s"],
  ["\u{1f600}", "gu", "a\u{1f600}b\u{1f600}"],
  ["\\udc00", "g", "𐀀\udc00"],
  ["\\udc00", "gu", "𐀀\udc00"],
  ["[^a]", "g", "aabĀ"],
  ["Ā+", "g", "aĀĀb"],
  ["^b", "m", "a\nb"],
  ["^b", "", "ab"],
  ["b$", "", "abab"],
  ["c", "y", "abc"],
  ["(a)|b", "g", "xbxa"],
  ["[\\q{xy|z}]", "gv", "axyz"],
];
const literals = [
  [/ab|cd/g, "xxabxcdxab"],
  [/\bfoo/g, "foo xfoo foo"],
  [/k/giu, "K \u212a k"],
  [/\u{1f600}/gu, "a\u{1f600}b\u{1f600}"],
  [/\udc00/gu, "\ud800\udc00\udc00"],
  [/[^a]/g, "aab\u0100"],
  [/c/y, "abc"],
  [/b$/, "abab"],
];
const runs = cases.map(([source, flags, input]) => [new RegExp(source, flags), input]);
for (const [regexp, input] of [...runs, ...literals]) {
  {
    const found = [];
    if (regexp.global || regexp.sticky) {
      regexp.lastIndex = 0;
      let match;
      while ((match = regexp.exec(input)) !== null) {
        found.push(match.index + ":" + JSON.stringify(match[0]));
        if (match[0] === "") regexp.lastIndex++;
        if (!regexp.global) break;
      }
      found.push("last " + regexp.lastIndex);
    } else {
      const match = regexp.exec(input);
      found.push(match && match.index + ":" + JSON.stringify(match[0]));
    }
    console.log(JSON.stringify(regexp.source), regexp.flags, found.join(" "));
  }
}

// lastIndex at the end and past a skipped run.
const late = /z/g;
late.lastIndex = 3;
console.log(late.test("zzzz"), late.lastIndex, late.test("zzzz"), late.lastIndex);
late.lastIndex = 9;
console.log(late.test("zzzz"), late.lastIndex);
console.log("a-b_c".split(/[-_]/), "x1y22".replace(/\d+/g, "#"));
console.log([..."a1b22c333".matchAll(/\d+/g)].map((m) => m.index + m[0]));
console.log("no digits".search(/\d/), "abc".search(/c/));
