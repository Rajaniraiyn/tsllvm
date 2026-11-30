exports.z = 0;
exports.a = 0;
exports.failed = false;
const values = {
  get z() { console.log("snapshot z"); return 1; },
  get a() { console.log("snapshot a"); return 2; },
};
Object.defineProperty(exports, "z", { get() { return values.z; } });
Object.defineProperty(exports, "a", { enumerable: true, get: function () { return values["a"]; } });
Object.defineProperty(exports, "failed", { get() { throw "getter error"; } });
Object.defineProperty(exports, "hidden", { get() { return 8; } });
Object.defineProperty(exports, "direct", { value: 4 });
