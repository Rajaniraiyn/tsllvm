{
  const value = 4;
  work().then(result => console.log(result));
  async function work() { return (await value) + 1; }
}
console.log(typeof work);
