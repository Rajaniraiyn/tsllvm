// difftest: compare-stderr
const error = new Error("original");
delete error.stack;
throw error;
