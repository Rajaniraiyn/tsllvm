// difftest: compare-stderr
console.log();
console.info("info", 1 + 2, true, null, undefined);
console.debug("debug %%");
console.error("%s %d %i %f %j %% %o %O %c end", -0, "3.5", "  -0x10", "1.5x", "\ud800", "\t", "a'\u008b", "ignored");
console.warn("%s %d %% %f", "warning", false);
console.error();
console.assert();
console.assert(false, "");
console.assert(0, "want %d", 1);
console.assert(false, null, "%s", 2);
console.assert(true, console.debug("assert arguments still run"));
console.warn("%o %O %j", "first line\nabcdefghijklmnopqrstuvwxabcdefghijklmnopqrstuvwxabcdefghijklmnopqrstuvwx", "both'\"quotes", undefined);

function lines(value, number) {
  console.log(value);
  console.warn(number);
  console.error("[%s|%s] %o", value, number, "\u007f");
  console.assert(number, "%s and %j", value, number);
  return console.info(value);
}

console.group("outer %s", "label");
console.groupCollapsed("nested\nheading");
console.log("multi\nline\n");
console.error("stderr\nline");
console.assert(false, "multi\nline");
console.log(lines("dynamic\u0000\ud800", -0));
console.groupEnd(console.info("groupEnd arguments still run"));
console.group();
console.warn("blank group");
console.groupEnd();
console.groupEnd();
console.groupEnd();
console.log("done");

function counts(label, reset) {
  console.count(label);
  console.count(label);
  console.countReset(reset);
  console.count(label);
}

console.count();
console.count(undefined);
console.countReset();
console.count("default");
console.groupCollapsed();
counts(42, "42");
counts(null, "null");
counts("two\nlines", "two\nlines");
counts("\ud800", "\ud800");
console.groupEnd();

function nested(depth) {
  if (depth === 0) return "base";
  console.log("%s %s", depth, nested(depth - 1));
  return depth;
}
nested(3);
