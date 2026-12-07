// Turning engine scores into what the UI shows.

import type { Color, GameStatus, Score } from "../engine/protocol";

/**
 * Share of the eval bar that belongs to White, in [0, 1].
 *
 * Centipawns map to an expected score with a logistic curve (the one
 * Lichess uses for its "winning chances"), so the bar moves a lot between
 * equal and +3 and hardly at all between +9 and +15, which matches how
 * decisive those advantages are.
 */
export function whiteShare(score: Score): number {
  if ("mate" in score) return score.mate > 0 ? 1 : 0;
  const winningChances = 2 / (1 + Math.exp(-0.00368208 * score.cp)) - 1;
  return 0.5 + winningChances / 2;
}

/** "+0.35", "-1.20", "0.00", "#3" (White mates), "-#2" (Black mates). */
export function formatScore(score: Score): string {
  if ("mate" in score) return score.mate > 0 ? `#${score.mate}` : `-#${-score.mate}`;
  const pawns = score.cp / 100;
  if (pawns === 0) return "0.00";
  return (pawns > 0 ? "+" : "") + pawns.toFixed(2);
}

/** Centipawns as pawns with a sign, e.g. 35 -> "+0.35". */
export function formatCp(cp: number): string {
  return formatScore({ cp });
}

const DRAW_REASON: Partial<Record<GameStatus, string>> = {
  stalemate: "stalemate",
  threefold: "threefold repetition",
  fifty_moves: "the fifty-move rule",
  insufficient_material: "insufficient material",
};

/**
 * Result line for a finished game, from the user's point of view, or null
 * while the game is on. `turn` is the side that would move next.
 */
export function resultText(status: GameStatus, turn: Color, human: Color): string | null {
  if (status === "ongoing") return null;
  if (status === "checkmate") return turn === human ? "Checkmate. Nega wins." : "Checkmate. You win!";
  return `Draw by ${DRAW_REASON[status]}.`;
}
