function fail() {
  function read() { return typeof x; }
  console.log('before captured TDZ');
  read();
  const x = 42;
}
fail();
