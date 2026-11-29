let x = 1.25;
let y = -0.75;
let vx = 0.25;
let vy = 0.125;
let checksum = 0;

for (let i = 0; i < 600000; i++) {
  const step = 0.01 / (1 + x * x + y * y);
  vx -= x * step;
  vy -= y * step;
  x += vx * 0.01;
  y += vy * 0.01;
  checksum += x * y;
}

console.log((checksum * 1000) | 0);
