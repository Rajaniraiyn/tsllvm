try {
  unknownBinding;
} catch (e) {
  console.log(typeof e);
  throw e;
} finally {
  console.log("before exit");
}
