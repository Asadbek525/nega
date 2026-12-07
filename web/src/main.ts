// The app: one game against the engine.
//
// The page owns the game (start FEN + list of UCI moves). After every
// change, update() cancels whatever the engine was doing, sends it the
// game, redraws, and then either asks the engine for its move or, on the
// user's turn, starts a background analysis that drives the eval bar and
// the best line. A generation counter makes late answers from an earlier
// state harmless.

import "./style.css";
import { START_FEN } from "./chess/board";
import { resultText } from "./chess/score";
import { CancelledError, createEngine } from "./engine/client";
import type { Color, GameState, SearchInfo } from "./engine/protocol";
import { fenTurn, formatLine, undoCount } from "./game";
import { ANALYSIS, DEFAULT_LEVEL, LEVELS, levelById, levelParams } from "./levels";
import { formatScore } from "./chess/score";
import { BoardView } from "./ui/board";
import { EvalBar } from "./ui/evalbar";
import { renderMoves } from "./ui/movelist";
import { WhyPanel } from "./ui/why";

const $ = <T extends HTMLElement>(id: string): T => document.getElementById(id) as T;

const ui = {
  status: $("status"),
  level: $<HTMLSelectElement>("level"),
  color: $<HTMLSelectElement>("color"),
  newGame: $<HTMLButtonElement>("new-game"),
  undo: $<HTMLButtonElement>("undo"),
  flip: $<HTMLButtonElement>("flip"),
  showLine: $<HTMLInputElement>("show-line"),
  score: $("score"),
  depth: $("depth"),
  pv: $("pv"),
  moves: $("moves"),
  version: $("version"),
  levelDesc: $("level-desc"),
};

const store = {
  get: (key: string): string | null => {
    try {
      return localStorage.getItem(`nega.${key}`);
    } catch {
      return null; // storage can be unavailable (private mode, iframes)
    }
  },
  set: (key: string, value: string): void => {
    try {
      localStorage.setItem(`nega.${key}`, value);
    } catch {
      /* not essential */
    }
  },
};

// ---------------------------------------------------------------- state --

const engine = createEngine();
const urlFen = new URLSearchParams(location.search).get("fen");
let startFen = urlFen ?? START_FEN;
let moves: string[] = [];
let human: Color = "white";
let level = levelById(Number(store.get("level")) || DEFAULT_LEVEL);
let state: GameState | null = null;
let generation = 0;

const board = new BoardView($("board"), (uci) => {
  moves.push(uci);
  void update();
});
const evalBar = new EvalBar($("evalbar"));
const why = new WhyPanel($("why"));

// ------------------------------------------------------------ game loop --

async function update(): Promise<void> {
  const gen = ++generation;
  engine.cancel();

  let next: GameState;
  try {
    next = await engine.position(startFen, moves);
  } catch (err) {
    if (err instanceof CancelledError || gen !== generation) return;
    if (startFen !== START_FEN) {
      // A bad ?fen= in the URL: fall back to the normal start position.
      ui.status.textContent = `Could not load that position (${(err as Error).message}).`;
      startFen = START_FEN;
      moves = [];
      void update();
    }
    return;
  }
  if (gen !== generation) return;
  state = next;
  render(next);

  // The breakdown is cheap (one static evaluation), so fetch it before the
  // engine starts thinking.
  try {
    const breakdown = await engine.explain();
    if (gen !== generation) return;
    why.render(breakdown);
  } catch (err) {
    if (err instanceof CancelledError || gen !== generation) return;
    console.error(err);
  }

  if (next.status !== "ongoing") {
    showFinalEval(next);
  } else if (next.turn === human) {
    void analyse(gen);
  } else {
    void engineMove(gen);
  }
}

function render(s: GameState): void {
  const yourTurn = s.status === "ongoing" && s.turn === human;
  board.setPosition({
    fen: s.fen,
    legal: s.legal,
    lastMove: moves.at(-1) ?? null,
    inCheck: s.in_check,
    interactive: yourTurn,
  });
  const start = fenTurn(startFen);
  renderMoves(
    ui.moves,
    s.history.map((m) => m.san),
    start.turn,
    start.moveNumber,
  );
  ui.undo.disabled = undoCount(moves.length, start.turn, human) === 0;
  ui.status.textContent =
    resultText(s.status, s.turn, human) ??
    (yourTurn ? (s.in_check ? "Check! Your move." : "Your move.") : "Nega is thinking…");
  ui.status.classList.toggle("finished", s.status !== "ongoing");
  // A best line belongs to the position it was computed for. The eval bar
  // and score keep their last value until the next search reports.
  ui.pv.textContent = "";
  ui.depth.textContent = "";
}

async function engineMove(gen: number): Promise<void> {
  const started = performance.now();
  try {
    const showLive = level.noiseCp === 0; // handicapped searches report no iterations
    const result = await engine.search(levelParams(level), (info) => {
      if (showLive && gen === generation) showInfo(info);
    });
    if (gen !== generation || !result.bestmove) return;
    if (showLive) showInfo(result);
    // Instant replies from the easy levels feel abrupt; pause briefly.
    await new Promise((r) => setTimeout(r, Math.max(0, 400 - (performance.now() - started))));
    if (gen !== generation) return;
    moves.push(result.bestmove);
    void update();
  } catch (err) {
    if (!(err instanceof CancelledError)) console.error(err);
  }
}

async function analyse(gen: number): Promise<void> {
  try {
    const result = await engine.search(ANALYSIS, (info) => {
      if (gen === generation) showInfo(info);
    });
    if (gen === generation) showInfo(result);
  } catch (err) {
    if (!(err instanceof CancelledError)) console.error(err);
  }
}

function showInfo(info: SearchInfo): void {
  if (!state) return;
  evalBar.setScore(info.score);
  ui.score.textContent = formatScore(info.score);
  ui.depth.textContent = `depth ${info.depth}`;
  const { turn, moveNumber } = fenTurn(state.fen);
  ui.pv.textContent = formatLine(info.pv_san, turn, moveNumber);
}

function showFinalEval(s: GameState): void {
  const text = s.status === "checkmate" ? (s.turn === "white" ? "0–1" : "1–0") : "½–½";
  const share = s.status === "checkmate" ? (s.turn === "white" ? 0 : 1) : 0.5;
  evalBar.setResult(share, text);
  ui.score.textContent = text;
  ui.depth.textContent = "";
  ui.pv.textContent = "";
}

function clearAnalysis(): void {
  evalBar.reset();
  ui.score.textContent = "–";
  ui.depth.textContent = "";
  ui.pv.textContent = "";
}

// ------------------------------------------------------------- controls --

function setOrientation(color: Color): void {
  board.setOrientation(color);
  evalBar.setOrientation(color);
}

function newGame(): void {
  const choice = ui.color.value;
  human = choice === "random" ? (Math.random() < 0.5 ? "white" : "black") : (choice as Color);
  moves = [];
  setOrientation(human);
  clearAnalysis();
  void update();
}

for (const l of LEVELS) {
  const option = new Option(`${l.id}. ${l.name}`, String(l.id));
  ui.level.append(option);
}
ui.level.value = String(level.id);
ui.levelDesc.textContent = level.description;
ui.level.addEventListener("change", () => {
  level = levelById(Number(ui.level.value));
  ui.levelDesc.textContent = level.description;
  store.set("level", String(level.id));
  // If the engine is thinking, let it start over at the new level.
  if (state && state.status === "ongoing" && state.turn !== human) void update();
});

ui.color.value = store.get("color") ?? "white";
ui.color.addEventListener("change", () => store.set("color", ui.color.value));

ui.newGame.addEventListener("click", newGame);
ui.undo.addEventListener("click", () => {
  const k = undoCount(moves.length, fenTurn(startFen).turn, human);
  if (k === 0) return;
  moves = moves.slice(0, moves.length - k);
  void update();
});
ui.flip.addEventListener("click", () =>
  setOrientation(board.getOrientation() === "white" ? "black" : "white"),
);

ui.showLine.checked = store.get("showLine") !== "0";
const applyShowLine = () => document.body.classList.toggle("hide-line", !ui.showLine.checked);
applyShowLine();
ui.showLine.addEventListener("change", () => {
  store.set("showLine", ui.showLine.checked ? "1" : "0");
  applyShowLine();
});

void engine.ready.then((v) => (ui.version.textContent = v));
newGame();
