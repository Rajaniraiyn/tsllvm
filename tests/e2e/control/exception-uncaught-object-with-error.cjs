// difftest: compare-stderr
Error.stackTraceLimit = 1;
throw { reason: new Error("nested") };
