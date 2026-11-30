for await (const item of [new Promise(() => {})]) {
  console.log(item);
}
