// Exercise the regular subset and capture-dependent backtracking on the same
// inputs. Keep result arrays observable only at the exec sites.
const token = /^(?:ab|a)+b(?:[0-9]+)?$/;
const mirrored = /^(?<fragment>[a-z]+):\k<fragment>$/;
let checksum = 0;
for (let i = 0; i < 40_000; i++) {
  const input = i % 3 ? "abaabaaab0042" : "abaabaaab?";
  if (token.test(input)) checksum++;
  const match = mirrored.exec(i % 2 ? "alpha:alpha" : "beta:alpha");
  if (match !== null) checksum += match.groups.fragment.length;
}
console.log(checksum);
