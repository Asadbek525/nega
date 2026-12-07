// Smoke test for the WebAssembly build: loads nega.js/nega.wasm in Node.js
// and drives the same C API the web worker uses.
//
//   node engine/tests/wasm_smoke.mjs build-wasm/nega.js
//
// The game logic itself is unit-tested natively (test_websession.cpp); this
// checks that the Emscripten build links, exports what the UI needs, can
// search without overflowing its stack and streams iteration reports.

import assert from "node:assert/strict";
import path from "node:path";
import { pathToFileURL } from "node:url";

const modulePath = process.argv[2];
if (!modulePath) {
  console.error("usage: node wasm_smoke.mjs <path/to/nega.js>");
  process.exit(2);
}

const { default: createNega } = await import(pathToFileURL(path.resolve(modulePath)).href);

const infos = [];
const Module = await createNega({ onInfo: (json) => infos.push(JSON.parse(json)) });
const api = {
  version: Module.cwrap("nega_version", "string", []),
  newGame: Module.cwrap("nega_new_game", "number", ["string"]),
  play: Module.cwrap("nega_play", "number", ["string"]),
  undo: Module.cwrap("nega_undo", "number", []),
  state: () => JSON.parse(Module.cwrap("nega_state", "string", [])()),
  explain: () => JSON.parse(Module.cwrap("nega_explain", "string", [])()),
  search: (depth, movetime, noise, seed) =>
    JSON.parse(
      Module.cwrap("nega_search", "string", ["number", "number", "number", "number"])(
        depth, movetime, noise, seed,
      ),
    ),
};

let failures = 0;
function test(name, fn) {
  try {
    fn();
    console.log(`[ OK ] ${name}`);
  } catch (err) {
    failures++;
    console.log(`[FAIL] ${name}\n${err.message}`);
  }
}

test("version", () => assert.match(api.version(), /^Nega \d+\.\d+\.\d+/));

test("start position state", () => {
  const s = api.state();
  assert.equal(s.turn, "white");
  assert.equal(s.status, "ongoing");
  assert.equal(s.legal.length, 20);
});

test("play, illegal move, undo", () => {
  assert.equal(api.play("e2e4"), 1);
  assert.equal(api.play("e2e4"), 0);
  assert.deepEqual(api.state().history, [{ uci: "e2e4", san: "e4" }]);
  assert.equal(api.undo(), 1);
  assert.equal(api.undo(), 0);
});

test("invalid FEN is rejected", () => assert.equal(api.newGame("garbage"), 0));

test("explain terms sum to the score", () => {
  api.newGame("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
  const e = api.explain();
  assert.equal(
    e.terms.reduce((sum, t) => sum + t.net, 0),
    e.score_white,
  );
});

test("deep search streams reports and finds mate", () => {
  api.newGame("r1bqkb1r/pppp1ppp/2n2n2/4p2Q/2B1P3/8/PPPP1PPP/RNB1K1NR w KQkq - 4 4");
  const r = api.search(0, 200, 0, 1);
  assert.equal(r.bestmove, "h5f7");
  assert.equal(r.bestmove_san, "Qxf7#");
  assert.deepEqual(r.score, { mate: 1 });
});

test("timed search on a busy position", () => {
  infos.length = 0;
  api.newGame("r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R w KQkq - 0 1");
  const start = Date.now();
  const r = api.search(0, 500, 0, 1);
  const elapsed = Date.now() - start;
  assert.ok(api.state().legal.includes(r.bestmove), `illegal bestmove ${r.bestmove}`);
  assert.ok(infos.length >= 3, `only ${infos.length} info reports`);
  assert.ok(elapsed < 1500, `search took ${elapsed} ms for a 500 ms budget`);
  console.log(`       depth ${r.depth}, ${r.nodes} nodes in ${elapsed} ms`);
});

test("handicapped search plays a legal move", () => {
  api.newGame("startpos");
  const r = api.search(2, 0, 200, 12345);
  assert.ok(api.state().legal.includes(r.bestmove));
});

console.log(failures ? `${failures} failure(s)` : "all WASM smoke tests passed");
process.exit(failures ? 1 : 0);
