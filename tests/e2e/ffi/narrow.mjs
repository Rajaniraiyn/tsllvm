// difftest: ffi-library interop
import { dlopen, types } from "node:ffi";

const { functions } = dlopen("./libinterop.so", {
  narrow8: { arguments: ["i8", types.BOOL], return: types.INT_8 },
  narrow16: { arguments: ["int16", "u16"], return: "uint16" },
  char_identity: { arguments: ["char"], return: "char" },
});
console.log(functions.narrow8(-128, 1), functions.narrow8(-128, 255));
console.log(functions.narrow16(-257, 65535), functions.char_identity(42));
console.log(Object.is(functions.narrow8(-0, 0), 0));
console.log(Object.isFrozen(types), Object.getPrototypeOf(types) === null, types.FLOAT_32);
function report(operation) {
  try {
    operation();
  } catch (error) {
    console.log(error.name, error.code, error.message);
  }
}
report(() => functions.narrow8(-129, 0));
report(() => functions.narrow8(3, true));
report(() => functions.narrow16(32768, 0));
report(() => functions.narrow16(0, 65536));
