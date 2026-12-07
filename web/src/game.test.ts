import { describe, expect, it } from "vitest";
import { formatScore, resultText, whiteShare } from "./chess/score";
import { fenTurn, formatLine, moveRows, turnAfter, undoCount } from "./game";
import { LEVELS, levelById, levelParams } from "./levels";

describe("undoCount", () => {
  it("takes back the engine reply and the user's move", () => {
    // User is White, 1.e4 e5: undo both.
    expect(undoCount(2, "white", "white")).toBe(2);
  });

  it("takes back one move while the engine is thinking", () => {
    // User is White and has just played 1.e4.
    expect(undoCount(1, "white", "white")).toBe(1);
  });

  it("cannot undo before the user has moved", () => {
    expect(undoCount(0, "white", "white")).toBe(0);
    // User is Black, the engine opened 1.e4: nothing of the user's to undo.
    expect(undoCount(1, "white", "black")).toBe(0);
    expect(undoCount(3, "white", "black")).toBe(2);
  });

  it("works from a position with Black to move", () => {
    expect(turnAfter("black", 1)).toBe("white");
    expect(undoCount(2, "black", "black")).toBe(2);
  });
});

describe("moveRows", () => {
  it("numbers moves from White's first move", () => {
    expect(moveRows(["e4", "e5", "Nf3"], "white", 1)).toEqual([
      { number: 1, white: "e4", black: "e5" },
      { number: 2, white: "Nf3", black: null },
    ]);
  });

  it("starts with an empty White half when Black moves first", () => {
    expect(moveRows(["Kd7", "Ra8"], "black", 40)).toEqual([
      { number: 40, white: null, black: "Kd7" },
      { number: 41, white: "Ra8", black: null },
    ]);
  });

  it("formats a line with move numbers", () => {
    expect(formatLine(["e4", "e5", "Nf3"], "white", 1)).toBe("1. e4 e5 2. Nf3");
    expect(formatLine(["Nf6", "Bg5", "h6"], "black", 12)).toBe("12... Nf6 13. Bg5 h6");
    expect(formatLine([], "white", 1)).toBe("");
  });

  it("reads turn and move number from a FEN", () => {
    expect(fenTurn("8/8/8/8/8/8/8/K6k b - - 3 40")).toEqual({ turn: "black", moveNumber: 40 });
    expect(fenTurn("8/8/8/8/8/8/8/K6k w - -")).toEqual({ turn: "white", moveNumber: 1 });
  });
});

describe("scores", () => {
  it("maps scores onto the eval bar", () => {
    expect(whiteShare({ cp: 0 })).toBeCloseTo(0.5);
    expect(whiteShare({ cp: 300 })).toBeGreaterThan(0.7);
    expect(whiteShare({ cp: -300 })).toBeCloseTo(1 - whiteShare({ cp: 300 }));
    expect(whiteShare({ cp: 1500 })).toBeLessThan(1);
    expect(whiteShare({ mate: 3 })).toBe(1);
    expect(whiteShare({ mate: -1 })).toBe(0);
  });

  it("formats scores", () => {
    expect(formatScore({ cp: 35 })).toBe("+0.35");
    expect(formatScore({ cp: -120 })).toBe("-1.20");
    expect(formatScore({ cp: 0 })).toBe("0.00");
    expect(formatScore({ mate: 3 })).toBe("#3");
    expect(formatScore({ mate: -2 })).toBe("-#2");
  });

  it("words game results from the user's side", () => {
    expect(resultText("ongoing", "white", "white")).toBeNull();
    expect(resultText("checkmate", "black", "white")).toBe("Checkmate. You win!");
    expect(resultText("checkmate", "white", "white")).toBe("Checkmate. Nega wins.");
    expect(resultText("threefold", "white", "black")).toBe("Draw by threefold repetition.");
  });
});

describe("levels", () => {
  it("has a limit on every level, so no search runs forever", () => {
    for (const l of LEVELS) expect(l.depth > 0 || l.movetimeMs > 0).toBe(true);
  });

  it("falls back to the default level for unknown ids", () => {
    expect(levelById(99).id).toBe(3);
  });

  it("draws a fresh non-zero seed for every move", () => {
    const p = levelParams(levelById(1), () => 0);
    expect(p.seed).toBe(1);
    expect(levelParams(levelById(1), () => 0.5).seed).toBe(2 ** 31 + 1);
  });
});
