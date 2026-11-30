const values = [];
for (let i = 0; i < 24; i++) {
  values[i] = i;
}
delete values[3];
values[26] = 26;
console.log(values[0], 3 in values, values[23], 24 in values, values[26]);

values[35] = -0;
for (let i = 36; i < 160; i++) {
  values[i] = i + 0.25;
}
console.log(values[1], 3 in values, 34 in values, 1 / values[35], values[159]);

values[150] = "widen";
values[361] = false;
console.log(values.length, values[150], values[159], values[361], 160 in values);

values[10000] = true;
console.log(values.length, values[10000], values[150], 3 in values);
