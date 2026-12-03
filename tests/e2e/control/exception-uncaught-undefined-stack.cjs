// difftest: compare-stderr
const error = new Error("original");
// Error.prototype.stack is an accessor, so an own undefined stack is what
// hides the creation stack from the fatal report.
Object.defineProperty(error, "stack", { value: undefined });
throw error;
