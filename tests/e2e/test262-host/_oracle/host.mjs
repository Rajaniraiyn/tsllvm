import { types } from "node:util";

Object.defineProperty(globalThis, "$262", {
  value: {
    global: globalThis,
    detachArrayBuffer(buffer, ...key) {
      if (!types.isArrayBuffer(buffer) || key.length) throw new TypeError();
      if (!buffer.detached) structuredClone(buffer, { transfer: [buffer] });
    },
  },
  writable: true,
  configurable: true,
});
