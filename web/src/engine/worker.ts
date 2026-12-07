// Engine worker: hosts the WebAssembly engine off the main thread.
//
// Every request runs synchronously inside the engine, so a search blocks
// this worker (never the page) until it finishes; requests that arrive in
// the meantime simply wait in the message queue. A search cannot be
// interrupted from outside: the page cancels one by terminating the worker
// and starting a fresh one (see client.ts).

/// <reference lib="webworker" />

import createNega from "nega-wasm";
import type { GameLine } from "./sync";
import { planSync } from "./sync";
import type { Request, Response, SearchParams } from "./protocol";

declare const self: DedicatedWorkerGlobalScope;

function post(message: Response): void {
  self.postMessage(message);
}

// Request id of the search in progress, so iteration reports can be routed
// to the right caller.
let searchId: number | null = null;

const engine = createNega({
  onInfo: (json) => {
    if (searchId !== null) post({ kind: "info", id: searchId, info: JSON.parse(json) });
  },
}).then((m) => {
  const api = {
    version: m.cwrap("nega_version", "string", []),
    newGame: m.cwrap("nega_new_game", "number", ["string"]),
    play: m.cwrap("nega_play", "number", ["string"]),
    undo: m.cwrap("nega_undo", "number", []),
    state: m.cwrap("nega_state", "string", []),
    explain: m.cwrap("nega_explain", "string", []),
    search: m.cwrap("nega_search", "string", ["number", "number", "number", "number"]),
  };
  post({ kind: "ready", version: api.version() });
  return api;
});

type Api = Awaited<typeof engine>;
let current: GameLine | null = null;

function syncPosition(api: Api, target: GameLine): unknown {
  const plan = planSync(current, target);
  current = null; // unknown until the plan has fully succeeded
  if (plan.kind === "reset") {
    if (!api.newGame(target.fen)) throw new Error(`invalid FEN: ${target.fen}`);
  } else {
    for (let i = 0; i < plan.undo; i++) api.undo();
  }
  for (const move of plan.play) {
    if (!api.play(move)) throw new Error(`illegal move: ${move}`);
  }
  current = { fen: target.fen, moves: [...target.moves] };
  return JSON.parse(api.state());
}

function search(api: Api, id: number, p: SearchParams): unknown {
  searchId = id;
  try {
    return JSON.parse(api.search(p.depth, p.movetimeMs, p.noiseCp, p.seed));
  } finally {
    searchId = null;
  }
}

self.onmessage = async (event: MessageEvent<Request>) => {
  const req = event.data;
  const api = await engine;
  try {
    let value: unknown;
    switch (req.kind) {
      case "position":
        value = syncPosition(api, { fen: req.fen, moves: req.moves });
        break;
      case "explain":
        value = JSON.parse(api.explain());
        break;
      case "search":
        value = search(api, req.id, req.params);
        break;
    }
    post({ kind: "result", id: req.id, value });
  } catch (err) {
    post({ kind: "error", id: req.id, error: err instanceof Error ? err.message : String(err) });
  }
};
