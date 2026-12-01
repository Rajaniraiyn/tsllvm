// difftest: ffi-library interop
import { dlopen } from "node:ffi";

function makeCallback() {
  const { lib, functions } = dlopen("./libinterop.so", {
    invoke_void_callback: { arguments: ["function"], return: "void" },
  });
  let count = 40;
  const address = lib.registerCallback(() => console.log(++count));
  const invoke = functions.invoke_void_callback;
  return () => invoke(address);
}

const call = makeCallback();
call();
setImmediate(call);
