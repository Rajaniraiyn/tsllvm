"use strict";

function assignMissing() {
  missingBeforeRhs = (globalThis.rhsRan = 5, 7);
}

try {
  assignMissing();
} catch (error) {
  console.log(error.name, globalThis.rhsRan);
}

function failRhs() {
  throw "rhs";
}

try {
  missingBeforeThrow = failRhs();
} catch (error) {
  console.log(error === "rhs");
}

try {
  ({ entry: missingBeforeGet } = {
    get entry() {
      globalThis.getterRan = 8;
      return 9;
    },
  });
} catch (error) {
  console.log(error.name, globalThis.getterRan);
}

globalThis.alreadyBound = 1;
alreadyBound = (globalThis.alreadyBound = 2, 3);
console.log(globalThis.alreadyBound);
