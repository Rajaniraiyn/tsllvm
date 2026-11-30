const counter = {
  value: 1,
  step(delta) {
    this.value = (this.value * 17 + delta) & 65535;
    return this.value;
  },
};

let checksum = 0;
for (let i = 0; i < 500000; ++i) checksum ^= counter.step(i);
console.log(checksum, counter.value);
