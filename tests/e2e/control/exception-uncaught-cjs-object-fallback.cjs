// difftest: compare-stderr
throw {
  get stack() {
    console.log("read stack");
    throw 1;
  },
  name: "Failure",
  message: "no stack",
};
