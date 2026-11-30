try {
  early = 40;
} catch (error) {
  console.log(error.name);
}
let early = 1;

let privateTotal = 0;
let sharedTotal = 0;

function updateShared(amount) {
  sharedTotal += amount;
}

for (let i = 0; i < 32; ++i) {
  try {
    privateTotal ^= i;
    if (i === 7) throw i;
    updateShared(i);
  } catch (value) {
    console.log(value === 7);
  }
}

console.log(early, privateTotal, sharedTotal);
