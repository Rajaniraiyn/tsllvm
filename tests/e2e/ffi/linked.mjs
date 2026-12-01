// difftest: ffi-library interop
import { dlopen, dlsym, getRawPointer } from "node:ffi";

const { lib, functions } = dlopen("./libinterop.so", {
  point_translate: { arguments: ["pointer", "int32", "int32"], return: "int32" },
});
const point = new Int32Array([11, 20]);
const translate = functions.point_translate;
console.log(translate(point, 3, 8), point[0], point[1]);
console.log(translate(getRawPointer(point), -3, -8), point[0], point[1]);
console.log(lib.path, translate.pointer === dlsym(lib, "point_translate"));
lib.close();
try {
  translate(point, 0, 0);
} catch (error) {
  console.log(error.code);
}

try {
  dlopen("./libinterop.so", {
    point_translate: { arguments: [], return: "invalid" },
    ffi_after_invalid_signature: { arguments: [], return: "int32" },
  });
} catch (error) {
  console.log(error.code, error.message);
}
