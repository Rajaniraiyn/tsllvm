import { types } from "node:util";
import { createContext, runInContext } from "node:vm";

function install(global) {
  const TypeError = global.TypeError;
  const host = {
    global,
    detachArrayBuffer(buffer, ...key) {
      if (!types.isArrayBuffer(buffer) || key.length) throw new TypeError();
      if (!buffer.detached) structuredClone(buffer, { transfer: [buffer] });
    },
    createRealm() {
      const context = createContext();
      return install(runInContext("globalThis", context));
    },
  };
  Object.defineProperty(global, "$262", {
    value: host,
    writable: true,
    configurable: true,
  });
  return host;
}

install(globalThis);
