import { failure } from "./reason.mjs";

for (let i = 0; i < 2; i++) {
  try {
    await import("./parent.mjs");
  } catch (error) {
    console.log("caught", error === failure);
  }
}
