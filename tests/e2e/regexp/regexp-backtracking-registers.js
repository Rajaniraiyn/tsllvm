// Backtracking must restore every capture, counter and lookaround register
// written after the choice it returns to, in literal and dynamic patterns.
function show(label, regexp, input) {
  const match = regexp.exec(input);
  console.log(label, match ? JSON.stringify([...match]) + " @" + match.index : "null", regexp.lastIndex);
}
const cases = [
  [/^(a+)(a*)b|^(a+)c/, "aaac"],
  [/(a|ab)(c|bcd)(d*)/, "abcd"],
  [/^(?:(a)|b)*$/, "abab"],
  [/^(?:(a)|(b))+$/, "aabba"],
  [/(z)((a+)?(b+)?(c))*/, "zaacbbbcac"],
  [/^(?:(x)?y)*z$/, "xyyxyz"],
  [/(?=(a+))a*b\1/, "baaabac"],
  [/(?=(a+?))(\1ab)/, "aaab"],
  [/(?!(a)b)(\w)(\w)/, "abac"],
  [/(?<=(\d+)(\d+))$/, "1053"],
  [/(?<=\$(\d+)\.(\d*))x|(\d)y/, "$10.53x 7y"],
  [/^(?:a{2,3}?(b)?){2}c/, "aaaabac"],
  [/(a{0,2}?)(a{1,3})(a*)$/, "aaaaa"],
  [/((a)|b)*?c/, "abac"],
  [/(.*?)(\d+)(.*)/, "abc123def456"],
  [/^(?:(\w)(?=\1)|\w)*$/, "aabbc"],
  [/\[(?:[^\[\]`]|(?<a>`+)[^`]+\k<a>(?!`))*?\]\((\w+)\)/, "x [a `]` b](url) y"],
  [/^(?:([a-z]+)(?:-|$))+/, "alpha-beta-gamma"],
  [/(?:(a)|(b)|(c))+?d/, "abcabd"],
];
for (const [regexp, input] of cases) {
  show(regexp.source, regexp, input);
  show("dynamic " + regexp.source, new RegExp(regexp.source, regexp.flags), input);
}
// Many registers and long backtracking: the choice stack and the trail
// outgrow their inline storage.
const wide = new RegExp("^" + "(\\w)(-)?".repeat(20) + "(\\d+?)(\\d*)(x)?$");
show("wide", wide, "abcdefghijklmnopqrst" + "1".repeat(80));
show("wide fail", wide, "abcdefghijklmnopqrst" + "1".repeat(80) + "y");
const lazy = /^(?:(a)|(b)|(c))*?(\w+?)(\1|\2|\3)?z$/;
show("lazy", lazy, "abcabc".repeat(10) + "cz");
const global = /(\w)(\d)?(?=(\w))/g;
let text = "";
for (const match of "a1b2cd3".matchAll(global)) text += JSON.stringify([...match]) + match.index;
console.log(text);
console.log("aXbXXc".split(/(X)(?:(X))?/));
console.log("2024-01-05 and 1999-12-31".replace(/(\d+)-(\d+)-(\d+)/g, "$3/$2/$1"));
