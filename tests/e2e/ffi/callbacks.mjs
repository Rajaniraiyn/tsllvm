// difftest: ffi-library interop
import { dlopen, getInt32, getRawPointer } from "node:ffi";

const { lib, functions } = dlopen("./libinterop.so", {
  invoke_callback: { arguments: ["function", "pointer", "int32", "float64"], return: "float64" },
  invoke_void_callback: { arguments: ["function"], return: "void" },
  invoke_scalar_callback: { arguments: ["function", "i8", "u32", "u64", "f32"], return: "i8" },
});
const point = new Int32Array([32]);
let count = 0;
const notify = lib.registerCallback(() => { ++count; });
const calculate = lib.registerCallback({ arguments: ["ptr", "i32", "double"], return: "f64" },
  (address, offset, number) => {
    functions.invoke_void_callback(notify);
    return getInt32(address) + offset + number + count;
  });
console.log(functions.invoke_callback(calculate, point, 4, 0.25));
console.log(functions.invoke_callback(calculate, getRawPointer(point), 1, 0.5), count);
const scalar = lib.registerCallback({ arguments: ["int8", "uint32", "uint64", "float"], return: "int8" },
  (small, word, wide, fraction) => {
    console.log(small, word, wide, Object.is(fraction, -0));
    return -128;
  });
console.log(functions.invoke_scalar_callback(scalar, -17, 4294967295, 18446744073709551615n, -0));
lib.unregisterCallback(scalar);
lib.unregisterCallback(notify);
try {
  lib.unregisterCallback(notify);
} catch (error) {
  console.log(error.name, error.code, error.message);
}
lib.close();
try {
  lib.unregisterCallback(calculate);
} catch (error) {
  console.log(error.code);
}
