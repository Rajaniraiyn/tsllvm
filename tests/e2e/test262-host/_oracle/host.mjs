import { types } from "node:util";
import { createContext, runInContext, runInThisContext } from "node:vm";

function install(global, evaluate) {
  const TypeError = global.TypeError;
  const host = {
    global,
    detachArrayBuffer(buffer, ...key) {
      if (!types.isArrayBuffer(buffer) || key.length) throw new TypeError();
      if (!buffer.detached) structuredClone(buffer, { transfer: [buffer] });
    },
    evalScript(source) {
      if (typeof source !== "string") throw new TypeError();
      return evaluate(source);
    },
    createRealm() {
      const context = createContext();
      return install(runInContext("globalThis", context), (source) => runInContext(source, context));
    },
  };
  Object.defineProperty(global, "$262", {
    value: host,
    writable: true,
    configurable: true,
  });
  return host;
}

install(globalThis, runInThisContext);
