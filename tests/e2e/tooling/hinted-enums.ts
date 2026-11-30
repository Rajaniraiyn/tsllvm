export declare enum Priority {
  Low = 1,
  High = 3,
}

declare enum Label {
  Open = "open",
  Closed = "closed",
}

function distance(a: Priority | 0, b: Priority.High) {
  return a - b;
}

function label(a: Label, b: Label) {
  return a - b;
}

console.log(distance(3, 3), distance(0, 3));
console.log(distance("4.5" as unknown as Priority, 3));
console.log(label("open" as Label, "closed" as Label));
