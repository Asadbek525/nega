import { describe, expect, it } from "vitest";
import type { Explain, ExplainTerm } from "../engine/protocol";
import { TERM_HELP, pawns, phaseText, summarize } from "./summary";

const IDS: [string, string][] = [
  ["material", "Material"],
  ["placement", "Piece placement"],
  ["doubled_pawns", "Doubled pawns"],
  ["isolated_pawns", "Isolated pawns"],
  ["passed_pawns", "Passed pawns"],
  ["mobility", "Mobility"],
  ["king_safety", "King safety"],
  ["bishop_pair", "Bishop pair"],
  ["rook_files", "Rooks on open files"],
];

/** An explain document with the given nets (everything else zero). */
function explain(nets: Record<string, number>): Explain {
  const terms: ExplainTerm[] = IDS.map(([id, label]) => {
    const net = nets[id] ?? 0;
    return {
      id,
      label,
      white: { mg: 0, eg: 0, value: Math.max(net, 0) },
      black: { mg: 0, eg: 0, value: Math.max(-net, 0) },
      net,
    };
  });
  const total = terms.reduce((s, t) => s + t.net, 0);
  return {
    fen: "",
    side_to_move: "white",
    phase: 24,
    max_phase: 24,
    score: total,
    score_white: total,
    terms,
  };
}

describe("summarize", () => {
  it("names the two biggest reasons for the leader", () => {
    expect(summarize(explain({ material: 300, mobility: 40, placement: 15 }))).toBe(
      "White is better by 3.55 pawns, mainly thanks to extra material (3.00) and more active pieces (0.40).",
    );
  });

  it("mentions the other side's best compensation", () => {
    expect(summarize(explain({ material: -320, king_safety: 45, mobility: -20 }))).toBe(
      "Black is better by 2.95 pawns, mainly thanks to extra material (3.20) and more active pieces (0.20). " +
        "White has some compensation in a safer king (0.45).",
    );
  });

  it("calls small totals equal and shows what balances", () => {
    expect(summarize(explain({ bishop_pair: 30, passed_pawns: -25 }))).toBe(
      "The position is about equal. White's edge in bishop pair (0.30) is balanced by Black's edge in passed pawns (0.25).",
    );
    expect(summarize(explain({ placement: 5 }))).toBe("The position is about equal.");
  });

  it("ignores terms below the mention threshold", () => {
    expect(summarize(explain({ material: 100, mobility: 9, king_safety: -9 }))).toBe(
      "White is better by 1.00 pawns, mainly thanks to extra material (1.00).",
    );
  });
});

describe("helpers", () => {
  it("formats pawns and phases", () => {
    expect(pawns(-125)).toBe("1.25");
    expect(phaseText(24, 24)).toBe("100% middlegame, 0% endgame");
    expect(phaseText(6, 24)).toBe("25% middlegame, 75% endgame");
  });

  it("explains every term the engine reports", () => {
    for (const [id] of IDS) expect(TERM_HELP[id]).toBeTruthy();
  });
});
