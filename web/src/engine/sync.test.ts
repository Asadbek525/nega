import { describe, expect, it } from "vitest";
import { planSync } from "./sync";

const START = "startpos-fen";

describe("planSync", () => {
  it("resets when the engine has no game or another start position", () => {
    expect(planSync(null, { fen: START, moves: ["e2e4"] })).toEqual({
      kind: "reset",
      play: ["e2e4"],
    });
    expect(planSync({ fen: "other", moves: [] }, { fen: START, moves: [] })).toEqual({
      kind: "reset",
      play: [],
    });
  });

  it("only plays new moves when the game was extended", () => {
    expect(
      planSync({ fen: START, moves: ["e2e4"] }, { fen: START, moves: ["e2e4", "e7e5", "g1f3"] }),
    ).toEqual({ kind: "update", undo: 0, play: ["e7e5", "g1f3"] });
  });

  it("undoes moves that were taken back", () => {
    expect(
      planSync({ fen: START, moves: ["e2e4", "e7e5", "g1f3"] }, { fen: START, moves: ["e2e4"] }),
    ).toEqual({ kind: "update", undo: 2, play: [] });
  });

  it("undoes back to the fork and replays a different line", () => {
    expect(
      planSync(
        { fen: START, moves: ["e2e4", "e7e5", "g1f3"] },
        { fen: START, moves: ["e2e4", "c7c5"] },
      ),
    ).toEqual({ kind: "update", undo: 2, play: ["c7c5"] });
  });

  it("does nothing for the same game", () => {
    expect(planSync({ fen: START, moves: ["d2d4"] }, { fen: START, moves: ["d2d4"] })).toEqual({
      kind: "update",
      undo: 0,
      play: [],
    });
  });
});
