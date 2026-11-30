function readMissing() {
  return missing;
}

function readTDZ() {
  console.log(tdz);
  let tdz;
}

function constWrite() {
  const value = 1;
  value = (console.log("assignment RHS"), 2);
}

function identity(value) {
  return value;
}

let saved;
try {
  try {
    readMissing();
  } catch (e) {
    saved = identity(e);
    console.log(typeof e, !!e, e !== null);
    throw e;
  }
} catch (e) {
  console.log(saved === e, e + "", e == "ReferenceError: missing is not defined");
}

try {
  readTDZ();
} catch (e) {
  console.log(typeof e, `${e}`);
}

try {
  constWrite();
} catch (e) {
  console.log(typeof e, `${e}`);
}

try {
  readMissing();
} catch (e) {
  console.log(saved !== e);
}
