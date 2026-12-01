const events = [];
const receiver = {
  get tag() {
    events.push("lookup");
    return function (parts, value) {
      events.push("call");
      console.log(this === receiver, value);
      return parts;
    };
  },
};
function atSite(value) {
  return receiver.tag`prefix\n${(events.push("substitution"), value)}\u{badZ}`;
}
const first = atSite(1);
const again = atSite(2);
const separate = receiver.tag`prefix\n${2}\u{badZ}`;
console.log(first === again, first === separate, first.raw === again.raw);
receiver.tag(null, (events.push("argument"), 4));
receiver.tag(...[null, (events.push("spread"), 5)]);
console.log(events.join(","));
console.log(JSON.stringify(first), JSON.stringify(first.raw), Object.isFrozen(first), Object.isFrozen(first.raw));
const descriptor = Object.getOwnPropertyDescriptor(first, "raw");
console.log(descriptor.writable, descriptor.enumerable, descriptor.configurable, 1 in first);

function plain(parts) {
  "use strict";
  console.log(this === undefined);
  return parts[0];
}
console.log(plain`value`, String.raw`é\n${3}🙂`);
try {
  const notCallable = 0;
  notCallable`${console.log("argument before error")}`;
} catch (error) {
  console.log(error.name);
}
