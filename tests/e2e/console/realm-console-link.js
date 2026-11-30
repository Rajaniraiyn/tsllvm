const savedLog = console.log;
console.log = (value) => savedLog("wrapped console", value);
console.log(42);
