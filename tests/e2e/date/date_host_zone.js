const date = new Date(NaN);
for (const instant of [
  0, 1710053999999, 1710054000000, 1730613599999, 1730613600000,
  1710054000000, 0, NaN,
]) {
  date.setTime(instant);
  console.log(date.getTimezoneOffset(), date.getHours(), date.getMinutes());
}
