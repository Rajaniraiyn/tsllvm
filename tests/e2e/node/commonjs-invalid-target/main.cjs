for (const load of [
  () => require("invalid-exports"),
  () => require.resolve("invalid-exports"),
  () => require("invalid-exports/subpath"),
  () => require.resolve("invalid-exports/subpath"),
]) {
  try {
    load();
  } catch (error) {
    console.log(error.name, error.code, error.message, "requireStack" in error);
  }
}
require("./node_modules/invalid-exports/self.cjs");
