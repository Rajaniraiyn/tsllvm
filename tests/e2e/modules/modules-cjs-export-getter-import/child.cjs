let count = 0;
Object.defineProperty(module, "exports", {
  get() {
    console.log("read", ++count, module.loaded);
    return count;
  },
});
