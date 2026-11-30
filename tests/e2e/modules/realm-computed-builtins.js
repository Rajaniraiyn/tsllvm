"use strict";

function choose(name) {
  return globalThis[name];
}

const DateType = choose("Date");
const MapType = choose("Map");
const ArrayType = choose("Uint8Array");
console.log(
  new DateType(0).toISOString(),
  new MapType().size,
  new ArrayType(1).length,
);
