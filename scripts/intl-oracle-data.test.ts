import assert from "node:assert/strict";
import { test } from "node:test";

import { oracleDataOffset } from "./intl-oracle-data.ts";

const symbol = " 32165: 0000000004c3b250 0x1f92ff0 OBJECT GLOBAL DEFAULT 16 icudt78_dat";
const segment = "  LOAD 0x30d2000 0x00000000034d2000 0x00000000034d2000 0x3e5e188 0x3e5e188 R 0x1000";

test("reads the entire ICU object from the file-backed ELF segment", () => {
  assert.equal(oracleDataOffset(`${segment}\n${symbol}\n`), 0x483b250);
  assert.equal(oracleDataOffset(`${segment}\n${symbol.replace("0x1f92ff0", "33107952")}\n`), 0x483b250);
  assert.throws(() => oracleDataOffset(`${segment}\n${symbol.replace("0x1f92ff0", "32")}\n`), /full ICU/);
  assert.throws(() => oracleDataOffset(`${segment.replace("0x3e5e188", "0x2000000")}\n${symbol}\n`), /outside/);
});
