class File {
  name: number;
  closed = 0;
  constructor(name: number) {
    this.name = name;
  }
  dispose(): number {
    this.closed = 1;
    console.log("closed");
    return 0;
  }
}
function useIt(): number {
  using f = new File(1);
  console.log(f.closed);
  return 0;
}
useIt();
console.log("after");
{
  using g = new File(2);
  console.log(g.closed);
}
console.log("done");
