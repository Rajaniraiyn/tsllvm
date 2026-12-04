"use strict";

function AssertionError(message) {
  if (!(this instanceof AssertionError)) return new AssertionError(message);
  this.message = message;
}

function fingerprint(value) {
  return Object.prototype.toString.call(value);
}

function sameItems(a, b) {
  for (let i = 0; i < a.length; i++) {
    if (a[i] !== b[i]) throw new AssertionError(fingerprint(a));
  }
}

sameItems([1, 2], [1, 2]);
try {
  sameItems([1, 2], [3, 4]);
} catch (error) {
  console.log(error.message);
}
