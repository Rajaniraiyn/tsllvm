import url, { URLSearchParams as Params } from "node:url";
import { URLSearchParams as Alias } from "url";
import { syncBuiltinESMExports } from "node:module";

const params = new Params("?z=last&tag=red&tag=blue&empty&=a+b&weird=%E0%A4%A%2B");
console.log(Params === URLSearchParams, Params === Alias, Params.length, params.size);
console.log(params.getAll("tag").join(","), params.has("tag", "blue"), params.get("missing"));
console.log(params.get(""), params.get("empty"), params.get("weird"), String(params));
params.delete("tag", "red");
params.append("z", "next");
params.set("empty", "✓");
params.append("\ud800", "🍎 ~*-_ .");
params.sort();
console.log(String(params), [...params.keys()].join("|"), [...params.values()].join("|"));
console.log(String(new Params(params)), String(new Params(null)));
console.log(String(new Params({ "\ud800": "first", "\ud801": "second", q: 5 })));
console.log(String(new Params([new Set(["name", "value"]), ["tag", 7]])));

const live = new Params("a=1");
const cursor = live.entries();
console.log(JSON.stringify(cursor.next()), JSON.stringify(cursor.next()));
live.append("b", "2");
console.log(JSON.stringify(cursor.next()), Object.prototype.toString.call(cursor));
live.forEach(function (value, key, owner) {
  console.log(key, value, owner === live, this.label);
  if (key === "a") owner.append("c", "3");
}, { label: "context" });
function originalCallback() {}
originalCallback.call = function (argument, value, key) {
  console.log(argument, value, key);
};
new Params("x=y").forEach(originalCallback, "override");
console.log(Object.prototype.toString.call(live), live[Symbol.iterator] === live.entries);

for (const run of [
  () => Params(),
  () => new Params([["only"]]),
  () => new Params({ [Symbol.iterator]: 4 }),
  () => params.set("only"),
  () => params.has(),
  () => Params.prototype.get.call({}),
  () => cursor.next.call({}),
  () => params.forEach(4),
  () => params.append(Symbol(), ""),
]) {
  try { run(); }
  catch (error) { console.log(error.name, error.code, error.message); }
}

url.URLSearchParams = 7;
syncBuiltinESMExports();
console.log(Params, Alias, URLSearchParams === live.constructor);
url.URLSearchParams = live.constructor;
syncBuiltinESMExports();
