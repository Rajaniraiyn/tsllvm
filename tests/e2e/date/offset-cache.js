// difftest: tz UTC America/New_York Europe/Berlin Asia/Kolkata

const instants = [
  Date.UTC(2025, 2, 9, 6, 59, 59, 999),
  Date.UTC(2025, 2, 9, 7, 0, 0, 0),
  Date.UTC(2025, 9, 26, 0, 59, 59, 999),
  Date.UTC(2025, 9, 26, 1, 0, 0, 0),
  Date.UTC(2025, 10, 2, 5, 59, 59, 999),
  Date.UTC(2025, 10, 2, 6, 0, 0, 0),
  -1, 0,
];
const date = new Date(0);
for (const index of [0, 2, 4, 1, 3, 5, 0, 5, 7, 6, 7]) {
  date.setTime(instants[index]);
  console.log(index, date.getTimezoneOffset());
}
