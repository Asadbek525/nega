// The page owns the game (start FEN + move list) and sends the whole of it
// with every request; the worker only has to bring its engine session in
// line. Doing that with the fewest operations matters because starting a
// new game clears the transposition table, which the engine reuses from
// one move to the next.

export interface GameLine {
  fen: string;
  moves: string[];
}

export type SyncPlan =
  | { kind: "reset"; play: string[] }
  | { kind: "update"; undo: number; play: string[] };

/** How to turn the engine's current game into `target`. */
export function planSync(current: GameLine | null, target: GameLine): SyncPlan {
  if (current === null || current.fen !== target.fen) {
    return { kind: "reset", play: [...target.moves] };
  }
  let common = 0;
  while (
    common < current.moves.length &&
    common < target.moves.length &&
    current.moves[common] === target.moves[common]
  ) {
    common++;
  }
  return {
    kind: "update",
    undo: current.moves.length - common,
    play: target.moves.slice(common),
  };
}
