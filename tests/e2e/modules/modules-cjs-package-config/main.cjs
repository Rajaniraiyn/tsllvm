for (const resolve of [false, true]) {
  try {
    if (resolve) require.resolve("mixed-exports");
    else require("mixed-exports");
  } catch (error) {
    console.log(error.name, error.code, error.message, "requireStack" in error);
  }
}
require("./node_modules/mixed-exports/self.cjs");
