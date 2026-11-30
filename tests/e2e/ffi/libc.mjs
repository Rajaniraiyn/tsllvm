import { dlclose, dlopen, dlsym, getRawPointer } from "node:ffi";

const { lib, functions } = dlopen(null, {
  abs: { arguments: ["int32"], return: "int32" },
  labs: { arguments: ["int64"], return: "int64" },
  strlen: { arguments: ["string"], return: "uint64" },
  strtof: { arguments: ["pointer", "pointer"], return: "float32" },
  strtod: { arguments: ["pointer", "pointer"], return: "float64" },
  memset: { arguments: ["pointer", "int32", "uint64"], return: "pointer" },
});
const abs = functions.abs;
console.log(abs(-42), functions.labs(-9007199254740993n), functions.labs(-33));
console.log(functions.strlen("é🙂"), functions.strtof("1.25", null));
console.log(Object.is(functions.strtod("-0", null), -0));
console.log(abs.name, abs.length, abs.pointer === dlsym(lib, "abs"));
console.log(lib.functions.abs === abs, lib.symbols.abs === abs.pointer);
console.log(Object.getPrototypeOf(functions) === null);

const bytes = new Uint8Array(6);
const view = new Uint8Array(bytes.buffer, 2, 3);
console.log(functions.memset(view, 41, view.byteLength) === getRawPointer(view));
console.log(bytes[1], bytes[2], bytes[4], bytes[5]);

function printError(operation) {
  try {
    operation();
  } catch (error) {
    console.log(error.name, error.code, error.message);
  }
}
printError(() => abs());
printError(() => abs(1.5));
printError(() => functions.labs(9007199254740992));
printError(() => functions.strlen("ab\0cd"));
dlclose(lib);
dlclose(lib);
printError(() => abs(3));
printError(() => dlopen("missing-tsllvm-ffi-fixture.so"));
