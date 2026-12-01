const failAt = module.parent.failAt;
let count = 0;
Object.defineProperty(module, "exports", {
  get() {
    count++;
    console.log("read", count, module.loaded);
    if (count === failAt) throw "getter failed";
    return count;
  },
});
