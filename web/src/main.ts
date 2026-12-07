import "./style.css";
import { START_FEN } from "./chess/board";
import { createEngine } from "./engine/client";
import { BoardView } from "./ui/board";

// Temporary wiring: both sides are moved by hand, the engine only checks
// legality. The game loop against the engine comes next.
const app = document.querySelector<HTMLDivElement>("#app")!;
app.style.maxWidth = "560px";
app.style.margin = "24px auto";

const engine = createEngine();
const startFen = new URLSearchParams(location.search).get("fen") ?? START_FEN;
const moves: string[] = [];
const board = new BoardView(app, (uci) => {
  moves.push(uci);
  void refresh();
});

async function refresh(): Promise<void> {
  const state = await engine.position(startFen, moves);
  board.setPosition({
    fen: state.fen,
    legal: state.legal,
    lastMove: moves.at(-1) ?? null,
    inCheck: state.in_check,
    interactive: state.status === "ongoing",
  });
}

void refresh();
