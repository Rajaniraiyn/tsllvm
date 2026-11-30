function run(seed) {
  let count = seed;
  const read = () => count;
  const nested = ((increment) => {
    count += increment;
    return () => count;
  })((count = 10, 5));
  console.log(read(), nested());
  count = 20;
  console.log(read(), nested());
}
run(1);

function beforeInitialization() {
  try {
    (() => value)();
  } catch (error) {
    console.log(error.name);
  }
  let value = 42;
  console.log((() => value)());
}
beforeInitialization();
