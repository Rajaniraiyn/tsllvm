import { readBackEdge } from "./peer_FIXTURE.js";

export function readEntry() {
  return typeof fixtureHarness === "function" ? fixtureHarness() : "source entry";
}

console.log(readBackEdge());
