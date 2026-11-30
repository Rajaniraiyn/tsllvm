function loop() {
  let chain = () => '';
  for (let i = 0; i < 4; i++) {
    const prev = chain;
    if (i === 1) continue;
    chain = () => prev() + i;
  }
  return chain;
}
console.log(loop()());

function loopMutations() {
  let first;
  let second;
  for (let i = 0, j = 10; i < 2; i++, j++) {
    const read = () => i + ',' + j;
    if (i === 0) {
      first = (v) => {
        if (v !== undefined) j = v;
        return read();
      };
    } else {
      second = read;
    }
  }
  console.log(first(), second(), first(99), second());
}
loopMutations();

function loopPhases() {
  let fromInit;
  let fromBody;
  let fromUpdate;
  for (let i = (fromInit = () => i, 0); i < 1; fromUpdate = () => i, i++) {
    fromBody = () => i;
  }
  return () => fromInit() + ',' + fromBody() + ',' + fromUpdate();
}
console.log(loopPhases()());

function blockCells() {
  let first;
  let second;
  let i = 0;
  while (i < 2) {
    let local = ++i;
    const f = () => ++local;
    if (i === 1) first = f;
    else second = f;
  }
  console.log(first(), first(), second());
}
blockCells();

function varLoop() {
  let first;
  let second;
  for (var i = 0; i < 2; i++) {
    if (i === 0) first = () => i;
    else second = () => i;
  }
  console.log(first(), second());
}
varLoop();
