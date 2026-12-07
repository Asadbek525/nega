// Game bookkeeping that does not need the engine.

import type { Color } from "./engine/protocol";

/** Side to move after `plies` half-moves from a position where `start` moves. */
export function turnAfter(start: Color, plies: number): Color {
  return plies % 2 === 0 ? start : start === "white" ? "black" : "white";
}

/**
 * How many half-moves "Undo" takes back: the fewest (at least one) that
 * leave the user to move again. Usually two (the engine's reply and the
 * user's move), one while the engine is still thinking about its reply,
 * and zero if the user has not moved yet.
 */
export function undoCount(plies: number, start: Color, human: Color): number {
  for (let k = 1; k <= plies; k++) {
    if (turnAfter(start, plies - k) === human) return k;
  }
  return 0;
}

/** Groups SAN moves into numbered rows: [["1.", "e4", "e5"], ...]. */
export function moveRows(
  sans: string[],
  start: Color,
  firstMoveNumber: number,
): { number: number; white: string | null; black: string | null }[] {
  const rows: { number: number; white: string | null; black: string | null }[] = [];
  let i = 0;
  let number = firstMoveNumber;
  if (start === "black" && sans.length > 0) {
    rows.push({ number, white: null, black: sans[0]! });
    i = 1;
    number++;
  }
  for (; i < sans.length; i += 2, number++) {
    rows.push({ number, white: sans[i]!, black: sans[i + 1] ?? null });
  }
  return rows;
}

/**
 * A line of SAN moves with move numbers, as it reads from a position where
 * `turn` is to move at move `moveNumber`: "12... Nf6 13. Bg5 h6".
 */
export function formatLine(sans: string[], turn: Color, moveNumber: number): string {
  const parts: string[] = [];
  let number = moveNumber;
  let side = turn;
  sans.forEach((san, i) => {
    if (side === "white") parts.push(`${number}. ${san}`);
    else parts.push(i === 0 ? `${number}... ${san}` : san);
    if (side === "black") number++;
    side = side === "white" ? "black" : "white";
  });
  return parts.join(" ");
}

/** Side to move and fullmove number of a FEN. */
export function fenTurn(fen: string): { turn: Color; moveNumber: number } {
  const fields = fen.trim().split(/\s+/);
  return {
    turn: fields[1] === "b" ? "black" : "white",
    moveNumber: Math.max(1, Number(fields[5]) || 1),
  };
}
