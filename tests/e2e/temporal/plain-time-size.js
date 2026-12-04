const fromTime = Temporal.PlainTime.from;
console.log(fromTime("23:59:59.001").hour);
