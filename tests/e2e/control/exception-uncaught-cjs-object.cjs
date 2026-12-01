// difftest: compare-stderr
const reason = {
  get stack() {
    console.log("stack read");
    return "custom";
  },
  status: 42,
};

function raise() {
  throw reason;
}
raise();
