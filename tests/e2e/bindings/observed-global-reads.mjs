console.log(typeof installedConformanceBinding);
Object.defineProperty(globalThis, "installedConformanceBinding", {
  configurable: true,
  get() {
    console.log("get", this === globalThis);
    return undefined;
  },
});
console.log(installedConformanceBinding, typeof installedConformanceBinding);
Reflect.defineProperty(globalThis, "installedConformanceBinding", { value: () => 42 });
console.log(installedConformanceBinding());
delete globalThis.installedConformanceBinding;
try { console.log(installedConformanceBinding); }
catch (error) { console.log(error.name, error.message); }
