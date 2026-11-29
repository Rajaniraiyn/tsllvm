console.log("before");
function readLater() { return late; }
console.log(typeof readLater);
readLater();
let late = 1;
console.log("unreachable");
