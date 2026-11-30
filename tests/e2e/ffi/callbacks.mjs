// difftest: ffi-library interop
import { dlopen, getInt32, getRawPointer } from "node:ffi";

const { lib, functions } = dlopen("./libinterop.so", {
  invoke_callback: { arguments: ["function", "pointer", "int32", "float64"], return: "float64" },
  invoke_void_callback: { arguments: ["function"], return: "void" },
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
