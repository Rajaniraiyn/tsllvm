// difftest: compare-stderr
Error.stackTraceLimit = 1;
const reason = new TypeError("created earlier");
throw reason;
