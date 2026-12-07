import { createEngine } from "./engine/client";
import { START_FEN } from "./chess/board";

const app = document.querySelector<HTMLDivElement>("#app")!;
const engine = createEngine();

const version = await engine.ready;
const state = await engine.position(START_FEN, ["e2e4"]);
const result = await engine.search({ depth: 0, movetimeMs: 300, noiseCp: 0, seed: 1 });
app.textContent = `${version}: after 1.e4 (${state.legal.length} replies) the engine plays ${result.bestmove_san}`;
