const realm = globalThis;
const name = ["Pro", "xy"].join("");
const Constructor = Reflect.get(realm, name);
const proxy = new Constructor({ value: 7 }, {
  get(target, key) {
    return Reflect.get(target, key) * 2;
  },
});
console.log(proxy.value);
