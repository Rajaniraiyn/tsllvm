"use strict";

function probe(x) {
  console.log("test", x);
  return x;
}

switch (probe(2)) {
  case probe("2"):
    console.log("wrong match");
    break;
  default:
    console.log("default");
  case probe(2):
    console.log("two");
  case probe(3):
    console.log("fallthrough");
}

switch (NaN) {
  case NaN:
    console.log("wrong NaN match");
  default:
    console.log("NaN default");
  case 0:
    console.log("default fallthrough");
}

switch (-0) {
  case 0:
    console.log("signed zero");
}

outer: for (let i = 0; i < 4; i++) {
  selection: switch (i) {
    case 0:
      try {
        continue outer;
      } finally {
        console.log("finally");
      }
    case 1:
      break;
    case 2:
      break selection;
    default:
      break outer;
  }
  console.log("after", i);
}

try {
  switch (2) {
    case 1:
      let skipped = 1;
    case 2:
      console.log(skipped);
  }
} catch (e) {
  console.log(e.name, e.message);
}

let key = 1;
switch (key) {
  case 1:
    let key = 4;
    console.log(key);
    break;
  case 2:
    console.log(key);
}

let previous;
for (let i = 0; i < 2; i++) {
  switch (i) {
    case 0:
    case 1:
      let n = i;
      if (i) console.log(previous(), read === previous);
      previous = read;
      function read() { return n; }
  }
}

function redeclared() { return "function"; }
var redeclared;
console.log(redeclared());
var redeclared = 9;
console.log(redeclared);
