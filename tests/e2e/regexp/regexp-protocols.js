const rx = /(?<name>a)(b)?/dg;
console.log("zab a".match(rx), rx.lastIndex);
const result = "za".match(/(?<name>a)(b)?/d);
console.log(result[0], result[2], result.index, result.input, result.groups.name);
console.log(result.indices[0], result.indices.groups.name);
console.log("x".match(/a/g), "😀".match(/(?:)/gu).length);
console.log("a-b--c".split(/(-)/, 5));
console.log("😀x".split(/(?:)/u), "".split(/a/), "".split(/(?:)/));

const sticky = /a/y;
sticky.lastIndex = -0;
console.log("a".search(sticky), Object.is(sticky.lastIndex, -0));
console.log("ba".search(sticky), Object.is(sticky.lastIndex, -0));
sticky.lastIndex = 7;
console.log("a".search(sticky), sticky.lastIndex);
console.log("a".replace(sticky, "!"), sticky.lastIndex);

console.log("zab a".replace(rx, "[$&][$1][$02][$<name>][$<other>]$$"));
console.log("abc".replace(/b/, "($`|$')"), "abc".replace(/abc/, "").length);
console.log("😀".replaceAll(/(?:)/gu, "!"));
console.log("abc".replaceAll("", "-"));
console.log("a a".replaceAll(/(a)/g, (match, capture, index, input) => {
  console.log(match, capture, index, input);
  return index;
}));

const re = /a/dg;
re.lastIndex = 1;
const iter = "aba".matchAll(re);
console.log(Object.prototype.toString.call(iter), iter[Symbol.iterator]() === iter);
const item = iter.next();
console.log(item.value.index, item.value.indices[0], item.done);
console.log(iter.next().done, iter.next().value, re.lastIndex);
console.log(Array.from("😀".matchAll(/(?:)/gu)).map(item => item.index));
const single = /x/[Symbol.matchAll]("xx");
console.log(single.next().value[0], single.next().done);
try {
  "a".matchAll(/a/);
} catch (error) {
  console.log(error.name, error.message);
}
try {
  "a".replaceAll(/a/, "b");
} catch (error) {
  console.log(error.name, error.message);
}

const saved = RegExp.prototype[Symbol.match];
const savedSearch = RegExp.prototype[Symbol.search];
const matcher = /a/;
matcher[Symbol.match] = function (input) {
  return "override:" + input;
};
console.log("a".match(matcher), saved.call(matcher, "ba")[0]);
const custom = {
  [Symbol.match]: input => "match:" + input,
  [Symbol.matchAll]: input => "matchAll:" + input,
  [Symbol.search]: input => "search:" + input,
  [Symbol.replace]: (input, replacement) => input + ":" + replacement,
  [Symbol.split]: (input, limit) => input + ":" + limit
};
custom.flags = "g";
console.log("x".match(custom), "x".matchAll(custom), "x".search(custom));
console.log("x".replace(custom, "r"), "x".replaceAll(custom, "r"), "x".split(custom, 2));
const receiver = {
  toString() {
    console.log("coercion");
    return "converted";
  }
};
const observesReceiver = { [Symbol.match]: value => value === receiver };
console.log(String.prototype.match.call(receiver, observesReceiver));

const customExec = {
  lastIndex: 3,
  exec(input) {
    console.log(input, this.lastIndex);
    this.lastIndex = 11;
    return { index: 4 };
  }
};
console.log(savedSearch.call(customExec, "input"), customExec.lastIndex);
const sequence = /./g;
let next = 0;
sequence.exec = function (input) {
  console.log("exec", next);
  if (next === input.length) return null;
  const index = next++;
  return { 0: input[index], length: 1, index };
};
console.log("ab".replace(sequence, (match, index) => {
  console.log("replace", index);
  return match.toUpperCase();
}));

const withSpecies = /a/g;
withSpecies.constructor = {
  [Symbol.species]: function (pattern, flags) {
    console.log(pattern === withSpecies, flags);
    return {
      lastIndex: 0,
      exec(input) {
        if (this.lastIndex !== 1) return null;
        this.lastIndex = 3;
        return { 0: input, 1: "capture", index: 1, length: 2 };
      }
    };
  }
};
withSpecies.lastIndex = 1;
console.log("zaa".matchAll(withSpecies).next().value[1]);
console.log("zaa!".split(withSpecies), withSpecies.lastIndex);

const original = RegExp;
console.log(globalThis.RegExp === original, rx instanceof original);
console.log(rx.constructor === original, original[Symbol.species] === original);
const forClone = /a/g;
forClone.lastIndex = 8;
console.log(RegExp(forClone) === forClone, new RegExp(forClone).lastIndex);

function replaceGlobal() {
  globalThis.RegExp = function (value) { this.value = value; return "patched " + value; };
  return "a";
}
const snapshotted = RegExp(replaceGlobal() ? "x" : "y");
console.log(snapshotted.source, RegExp("a"));
console.log(new RegExp("value").value);
globalThis.RegExp = original;
console.log(new RegExp("a") instanceof RegExp, "a".search(/a/));

const stringMatch = String.prototype.match;
String.prototype.match = function (pattern) {
  return this + ":" + pattern.source;
};
console.log("a".match(/b/), stringMatch.call("ba", /a/)[0]);
String.prototype.match = stringMatch;

const flagOrder = {
  get flags() {
    console.log("flags first");
    return "g";
  },
  get [Symbol.match]() {
    console.log("is regexp");
    return true;
  },
  get [Symbol.matchAll]() {
    console.log("method");
    return value => "found " + value;
  }
};
console.log("a".matchAll(flagOrder));

const toClose = "aa".matchAll(/a/g);
toClose.return = function () {
  console.log("closed");
  throw "close error";
};
try {
  Array.from(toClose, () => { throw "mapper error"; });
} catch (error) {
  console.log(error === "mapper error");
}
