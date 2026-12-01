import assert from "node:assert/strict";
import { test } from "node:test";
import { downloadCorpusFile } from "./corpus-fetch.ts";

const url = "https://example.test/source.ts";

test("retries a rate-limited corpus download", async (t) => {
  const bytes = Buffer.from("export const value = 1;\n");
  const fetch = t.mock.method(globalThis, "fetch", async () => new Response(bytes));
  fetch.mock.mockImplementationOnce(async () => new Response("Rate limited", { status: 429 }));

  assert.deepEqual(await downloadCorpusFile(url), bytes);
  assert.equal(fetch.mock.callCount(), 2);
});

test("reports a corpus download that stays rate-limited", async (t) => {
  const fetch = t.mock.method(globalThis, "fetch", async () =>
    new Response("Rate limited", { status: 429, headers: { "Retry-After": "0" } }));

  await assert.rejects(downloadCorpusFile(url), { message: `${url}: HTTP 429` });
  assert.equal(fetch.mock.callCount(), 4);
});
