// difftest: compare-stderr
Error.stackTraceLimit = 1;
const reason = new TypeError("outer", { cause: new Error("inner") });
reason.info = 42;
throw reason;
