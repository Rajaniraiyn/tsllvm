console.log(((a, b = 7) => a + b)(5));

console.log((function (value) {
  "use strict";
  return value + ":" + (this === undefined) + ":" + (new.target === undefined);
})(9, console.log("extra argument")));

try {
  (() => { throw "literal throw"; })();
} catch (error) {
  console.log(error);
}

function closureWithCapture(captured) {
  return (() => captured)();
}
console.log(closureWithCapture(13));

console.log((function () { return arguments.length; })(1, 2));
console.log(((a, b) => a + b)(...[3, 4]));
