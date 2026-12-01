const values = [0, 1, 2];
Object.defineProperty(values, "length", { writable: false });
values.fill(1.25, 1);
values.fill("wide", 2);
console.log(values.join("|"), values.length);

const holey = [1, , 3];
Object.setPrototypeOf(holey, {
  set 1(value) {
    console.log("inherited", value);
  },
});
Array.prototype.fill.call(holey, 9);
console.log(holey[0], Object.hasOwn(holey, "1"), holey[2]);

const blocked = [0, 1, 2];
Object.defineProperty(blocked, "1", { writable: false });
try {
  blocked.fill(9);
} catch (error) {
  console.log(error.name, blocked.join("|"));
}

const typed = new Int8Array(2);
Array.prototype.fill.call(typed, 257);
console.log(typed[0], typed[1]);
