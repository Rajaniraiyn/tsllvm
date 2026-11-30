// Enter shared storage, save a prefix, branch off it, then grow past capacity.
let text = "";
for (let i = 0; i < 72; ++i) text += "é";
const prefix = text;
const map = new Map();
map.set(prefix, 42);
const lead = prefix + "\uD83D";
const pair = lead + "\uDE00";
const fork = prefix + "!";
const doubled = pair + pair;
text = pair;
for (let i = 0; i < 250; ++i) text += "x";
console.log(prefix.length, lead.length, pair.length, text.length);
console.log(prefix.charCodeAt(71), lead.charCodeAt(72), pair.codePointAt(72));
console.log(doubled.length, doubled.codePointAt(146));
console.log(map.get(text.slice(0, 72)), map.has(fork), fork.charAt(72));
console.log(JSON.stringify(lead.slice(71)), JSON.stringify(pair.slice(71)));

const left = { valueOf() { console.log("left"); return prefix; } };
const right = { valueOf() { console.log("right"); return "a"; } };
console.log((left + right).charAt(72));
