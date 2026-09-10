class Node {
  value: number;
  next: Node;
  constructor(value: number) {
    this.value = value;
  }
}
let a = new Node(1);
let b = new Node(2);
a.next = b;
b.next = a;
console.log(a.next.value);
console.log(b.next.value);
console.log(a.next.next.value);
