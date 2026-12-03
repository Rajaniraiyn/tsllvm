// difftest: compare-stderr
const reason = {
  deep: { a: { b: { c: { d: "visible" } } } },
  get computed() {
    console.log("computed");
    return 0;
  },
  get stack() {
    console.log("read stack");
    return "user stack";
  },
};
reason.self = reason;
throw reason;
