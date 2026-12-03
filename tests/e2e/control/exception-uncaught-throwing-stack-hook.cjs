// difftest: compare-stderr
Error.prepareStackTrace = () => {
  console.log("prepare");
  throw "prepare failed";
};
throw new Error("original");
