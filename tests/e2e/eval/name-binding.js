const callable = function inside() {
  console.log(eval("inside") === inside);
  eval("inside = 0");
  const getter = eval("() => inside");
  return getter;
};
console.log(callable()() === callable);

const strict = function inner() {
  "use strict";
  try {
    eval("inner = 0");
  } catch (error) {
    console.log(error.name, error.message);
  }
};
strict();
