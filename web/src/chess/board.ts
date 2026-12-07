// Small, DOM-free chess helpers for the UI. All rules (legal moves, check,
// game end) come from the engine; this file only reads FEN piece placement
// and works with square names and UCI move strings.

import type { Color } from "../engine/protocol";

export type PieceType = "K" | "Q" | "R" | "B" | "N" | "P";

export interface Piece {
  color: Color;
  type: PieceType;
}

/** Squares are 0..63 with a1 = 0, b1 = 1, ..., h8 = 63 (as in the engine). */
export type Square = number;

export const START_FEN = "rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR w KQkq - 0 1";

export function squareName(sq: Square): string {
  return "abcdefgh"[sq % 8]! + String(Math.floor(sq / 8) + 1);
}

export function parseSquare(name: string): Square | null {
  if (!/^[a-h][1-8]$/.test(name)) return null;
  return (name.charCodeAt(1) - 49) * 8 + (name.charCodeAt(0) - 97);
}

export const fileOf = (sq: Square): number => sq % 8;
export const rankOf = (sq: Square): number => Math.floor(sq / 8);

/** Piece placement of a FEN as a 64-entry array (index = square). */
export function parsePlacement(fen: string): (Piece | null)[] {
  const board: (Piece | null)[] = new Array(64).fill(null);
  const ranks = fen.split(" ")[0]!.split("/");
  if (ranks.length !== 8) throw new Error(`bad FEN placement: ${fen}`);
  ranks.forEach((row, i) => {
    const rank = 7 - i;
    let file = 0;
    for (const ch of row) {
      if (/[1-8]/.test(ch)) {
        file += Number(ch);
      } else {
        const type = ch.toUpperCase() as PieceType;
        if (!"KQRBNP".includes(type) || file > 7) throw new Error(`bad FEN placement: ${fen}`);
        board[rank * 8 + file] = { color: ch === type ? "white" : "black", type };
        file++;
      }
    }
    if (file !== 8) throw new Error(`bad FEN placement: ${fen}`);
  });
  return board;
}

export interface UciMove {
  from: Square;
  to: Square;
  promotion: PieceType | null;
}

export function parseUci(uci: string): UciMove | null {
  const from = parseSquare(uci.slice(0, 2));
  const to = parseSquare(uci.slice(2, 4));
  if (from === null || to === null || uci.length > 5) return null;
  const p = uci[4];
  if (p !== undefined && !"qrbn".includes(p)) return null;
  return { from, to, promotion: p ? (p.toUpperCase() as PieceType) : null };
}

/** Legal UCI moves starting on `from`. */
export function movesFrom(legal: string[], from: Square): string[] {
  const name = squareName(from);
  return legal.filter((m) => m.startsWith(name));
}

/**
 * The legal moves from `from` to `to`: none, one, or the four promotion
 * choices (which the UI resolves with a piece picker).
 */
export function movesBetween(legal: string[], from: Square, to: Square): string[] {
  const prefix = squareName(from) + squareName(to);
  return legal.filter((m) => m.startsWith(prefix));
}

/** Square of `color`'s king, or null if absent. */
export function kingSquare(board: (Piece | null)[], color: Color): Square | null {
  const i = board.findIndex((p) => p?.type === "K" && p.color === color);
  return i < 0 ? null : i;
}
