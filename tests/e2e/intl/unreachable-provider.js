function neverInvoked() {
  return new Intl.NumberFormat("en-US").format(1000);
}
console.log("hello without locale data");
