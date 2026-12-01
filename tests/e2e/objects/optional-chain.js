function key() { console.log("key"); return "method"; }
function argument() { console.log("argument"); return 7; }
function missing() { console.log("base"); return null; }
const object = {
  marker: 3,
  get method() {
    console.log("get");
    return function (value) { console.log("receiver", this === object); return value + this.marker; };
  },
  get remove() { throw "getter must not run"; },
  tag(parts) { return this.marker + parts[0]; },
};

console.log(missing()?.[key()](argument()).missing);
console.log(object?.[key()](argument()));
console.log(object.method?.(argument()));
console.log((object?.method)(...[4]));
console.log((object?.tag)`tag`);
console.log(delete missing()?.[key()], delete object?.remove, "remove" in object);
try { console.log((missing()?.ignored).property); }
catch (error) { console.log(error.name, error.message); }

function ordinary(value) { return value + 1; }
console.log(ordinary?.(1));

class C {
  #method(value) { return this === instance ? value : 0; }
  call(target) { return target?.#method?.(8); }
}
const instance = new C();
console.log(instance.call(null), instance.call(instance));

function readMember(target, optional) {
  if (optional) return target?.[key()];
  return target[key()];
}
console.log(readMember(null, true));
console.log(typeof readMember(object, true), typeof readMember(object, false));
