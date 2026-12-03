// difftest: compare-stderr
throw Object.assign(Object.create(null), { code: 7, message: "failure" });
