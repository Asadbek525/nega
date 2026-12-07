// Types shared by the page and the engine worker: the JSON documents the
// C++ WebSession produces (see engine/src/websession.hpp) and the messages
// exchanged over postMessage.

export type Color = "white" | "black";

export type GameStatus =
  | "ongoing"
  | "checkmate"
  | "stalemate"
  | "threefold"
  | "fifty_moves"
  | "insufficient_material";

export interface PlayedMove {
  uci: string;
  san: string;
}

export interface GameState {
  fen: string;
  turn: Color;
  status: GameStatus;
  in_check: boolean;
  legal: string[];
  history: PlayedMove[];
}

/** Always from White's point of view; mate > 0 means White mates. */
export type Score = { cp: number } | { mate: number };

export interface SearchInfo {
  depth: number;
  nodes: number;
  time_ms: number;
  score: Score;
  pv: string[];
  pv_san: string[];
}

export interface SearchResult extends SearchInfo {
  bestmove: string | null;
  bestmove_san: string | null;
}

export interface TermSide {
  mg: number;
  eg: number;
  /** Tapered value, from this colour's own point of view. */
  value: number;
}

export interface ExplainTerm {
  id: string;
  label: string;
  white: TermSide;
  black: TermSide;
  /** white.value - black.value; the nets sum exactly to score_white. */
  net: number;
}

export interface Explain {
  fen: string;
  side_to_move: Color;
  phase: number;
  max_phase: number;
  score: number;
  score_white: number;
  terms: ExplainTerm[];
}

export interface SearchParams {
  /** 0 = no depth limit. */
  depth: number;
  /** 0 = no time limit. */
  movetimeMs: number;
  /** Strength handicap, see WebSearchParams::noise_cp. */
  noiseCp: number;
  seed: number;
}

export type Request =
  | { id: number; kind: "position"; fen: string; moves: string[] }
  | { id: number; kind: "explain" }
  | { id: number; kind: "search"; params: SearchParams };

export type Response =
  | { kind: "ready"; version: string }
  | { kind: "info"; id: number; info: SearchInfo }
  | { kind: "result"; id: number; value: unknown }
  | { kind: "error"; id: number; error: string };
