const values = new Int16Array(2);
values[0] = 9;
values[1] = -12;
const result = Array.of(Math.abs(values[1]), values[0]);
console.log(result[0], result[1]);
