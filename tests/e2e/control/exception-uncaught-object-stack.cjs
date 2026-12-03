// difftest: compare-stderr
Error.prepareStackTrace = (error) => ({ message: error.message, error });
throw new Error("original");
