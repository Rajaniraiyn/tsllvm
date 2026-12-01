function run(seed) {
  function entry() {
    return middle();
  }
  function middle() {
    function invoke() {
      return leaf();
    }
    return invoke();
  }
  function leaf() {
    return seed;
  }

  console.log(entry(), typeof middle);
  seed += 2;
  console.log(entry());
}

run(40);
