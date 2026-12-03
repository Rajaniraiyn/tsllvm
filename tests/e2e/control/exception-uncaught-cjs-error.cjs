// difftest: compare-stderr
Error.stackTraceLimit = 1;
const reason = new Error("created earlier");
throw reason;
