// Difficulty levels. The easy ones search shallowly and blur their move
// choice with random noise (see WebSearchParams::noise_cp in the engine),
// so they play plausible but beatable moves instead of random ones; the
// strong ones play at full strength with a time limit per move.

import type { SearchParams } from "./engine/protocol";

export interface Level {
  id: number;
  name: string;
  description: string;
  depth: number;
  movetimeMs: number;
  noiseCp: number;
}

export const LEVELS: readonly Level[] = [
  { id: 1, name: "Beginner", description: "Looks one move ahead, often errs", depth: 1, movetimeMs: 0, noiseCp: 300 },
  { id: 2, name: "Casual", description: "Two moves ahead, sometimes errs", depth: 2, movetimeMs: 0, noiseCp: 150 },
  { id: 3, name: "Club", description: "Three moves ahead, small inaccuracies", depth: 3, movetimeMs: 0, noiseCp: 60 },
  { id: 4, name: "Strong", description: "Full strength, 0.5 s per move", depth: 0, movetimeMs: 500, noiseCp: 0 },
  { id: 5, name: "Expert", description: "Full strength, 1.5 s per move", depth: 0, movetimeMs: 1500, noiseCp: 0 },
  { id: 6, name: "Maximum", description: "Full strength, 3 s per move", depth: 0, movetimeMs: 3000, noiseCp: 0 },
];

export const DEFAULT_LEVEL = 3;

export function levelById(id: number): Level {
  return LEVELS.find((l) => l.id === id) ?? LEVELS[DEFAULT_LEVEL - 1]!;
}

/** Search parameters for the engine's move at `level`. */
export function levelParams(level: Level, random: () => number = Math.random): SearchParams {
  return {
    depth: level.depth,
    movetimeMs: level.movetimeMs,
    noiseCp: level.noiseCp,
    // A fresh seed per move, so the easy levels do not repeat themselves.
    seed: Math.floor(random() * 2 ** 32) + 1,
  };
}

/** Full-strength analysis shown in the eval bar while the user thinks. */
export const ANALYSIS: SearchParams = { depth: 18, movetimeMs: 2500, noiseCp: 0, seed: 1 };
