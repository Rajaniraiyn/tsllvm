let long = "x";
try {
  for (let i = 0; i < 29; i++) {
    long += long;
  }
  console.log("unexpected success");
} catch (e) {
  console.log(typeof e, `${e}`);
}
