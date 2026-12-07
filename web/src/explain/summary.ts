// Turns the engine's evaluation breakdown into plain English. Every number
// here comes straight from the explain JSON; this file only chooses which
// terms to mention and how to phrase them.

import type { Explain, ExplainTerm } from "../engine/protocol";

/** Terms smaller than this (centipawns) are not worth a mention. */
export const MENTION_CP = 10;
/** Totals smaller than this count as an equal position. */
export const EQUAL_CP = 30;

/** "<side> has ..." phrasing of an advantage in each term. */
const ADVANTAGE: Record<string, string> = {
  material: "extra material",
  placement: "better-placed pieces",
  doubled_pawns: "fewer doubled pawns",
  isolated_pawns: "fewer isolated pawns",
  passed_pawns: "stronger passed pawns",
  mobility: "more active pieces",
  king_safety: "a safer king",
  bishop_pair: "the bishop pair",
  rook_files: "rooks on open files",
};

/** What each term measures, for the expandable details. */
export const TERM_HELP: Record<string, string> = {
  material:
    "Sum of the piece values: pawn about 0.9, knight 3, bishop 3.3, rook 5, queen 10 (slightly different in the endgame).",
  placement:
    "Piece-square tables: a bonus or penalty for every piece on its square, e.g. knights in the centre, a king tucked away in the middlegame but active in the endgame.",
  doubled_pawns: "Penalty for every extra pawn of one colour on the same file.",
  isolated_pawns: "Penalty for every pawn with no friendly pawn on a neighbouring file.",
  passed_pawns:
    "Bonus for pawns that no enemy pawn can stop, growing as they advance and in the endgame.",
  mobility:
    "Safe squares the knights, bishops, rooks and queens can move to, compared with a typical number.",
  king_safety:
    "Pawn shield in front of the king, minus enemy attacks on the squares around it. Matters mostly in the middlegame.",
  bishop_pair: "Bonus for keeping both bishops, which together cover every square.",
  rook_files: "Bonus for rooks on open files (no pawns) or half-open files (no own pawns).",
};

/** Centipawns as unsigned pawns: 125 -> "1.25". */
export function pawns(cp: number): string {
  return (Math.abs(cp) / 100).toFixed(2);
}

function advantage(t: ExplainTerm): string {
  return ADVANTAGE[t.id] ?? t.label.toLowerCase();
}

function list(items: string[]): string {
  if (items.length <= 1) return items.join("");
  return `${items.slice(0, -1).join(", ")} and ${items.at(-1)}`;
}

/** One or two sentences on who is better and why. */
export function summarize(e: Explain): string {
  const total = e.score_white;
  const byWeight = (a: ExplainTerm, b: ExplainTerm) => Math.abs(b.net) - Math.abs(a.net);
  const forWhite = e.terms.filter((t) => t.net >= MENTION_CP).sort(byWeight);
  const forBlack = e.terms.filter((t) => t.net <= -MENTION_CP).sort(byWeight);

  if (Math.abs(total) < EQUAL_CP) {
    const head = "The position is about equal.";
    const w = forWhite[0];
    const b = forBlack[0];
    if (w && b) {
      const edge = (t: ExplainTerm) => `edge in ${t.label.toLowerCase()} (${pawns(t.net)})`;
      return `${head} White's ${edge(w)} is balanced by Black's ${edge(b)}.`;
    }
    return head;
  }

  const leader = total > 0 ? "White" : "Black";
  const other = total > 0 ? "Black" : "White";
  const pros = total > 0 ? forWhite : forBlack;
  const cons = total > 0 ? forBlack : forWhite;
  const reasons = pros.slice(0, 2).map((t) => `${advantage(t)} (${pawns(t.net)})`);

  let text = `${leader} is better by ${pawns(total)} pawns`;
  text += reasons.length ? `, mainly thanks to ${list(reasons)}.` : ".";
  const comp = cons[0];
  if (comp) text += ` ${other} has some compensation in ${advantage(comp)} (${pawns(comp.net)}).`;
  return text;
}

/** "70% middlegame, 30% endgame". */
export function phaseText(phase: number, maxPhase: number): string {
  const mg = Math.round((phase / maxPhase) * 100);
  return `${mg}% middlegame, ${100 - mg}% endgame`;
}
