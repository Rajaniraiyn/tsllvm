function install(value) {
  installedImplicitBinding = value;
}

function read() {
  return installedImplicitBinding;
}

function updateStrict() {
  "use strict";
  installedImplicitBinding += 1;
}

console.log(typeof installedImplicitBinding);
install(40);
console.log(read(), globalThis.installedImplicitBinding);
updateStrict();
console.log(read());
console.log(delete installedImplicitBinding, typeof installedImplicitBinding);

try {
  updateStrict();
} catch (error) {
  console.log(error.name);
}

Object.defineProperty(globalThis, "installedImplicitBinding", {
  value: 7,
  configurable: true,
});
install(90);
console.log(read());
try {
  updateStrict();
} catch (error) {
  console.log(error.name);
}
console.log(delete globalThis.installedImplicitBinding, typeof installedImplicitBinding);
console.log(delete exports);

const inherited = Object.getPrototypeOf(globalThis);
const writes = [];
Object.setPrototypeOf(globalThis, new Proxy(inherited, {
  has() { throw new Error("unexpected has trap"); },
  set(_, key, value, receiver) {
    writes.push([key, value, receiver === globalThis]);
    return true;
  },
}));
function setThroughPrototype() {
  "use strict";
  installedImplicitBinding = 42;
}
setThroughPrototype();
Object.setPrototypeOf(globalThis, inherited);
console.log(writes[0].join(":"));
