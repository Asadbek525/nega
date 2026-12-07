import { describe, expect, it } from "vitest";
import {
  START_FEN,
  kingSquare,
  movesBetween,
  movesFrom,
  parsePlacement,
  parseSquare,
  parseUci,
  squareName,
} from "./board";

describe("squares", () => {
  it("round-trips every square name", () => {
    for (let sq = 0; sq < 64; sq++) expect(parseSquare(squareName(sq))).toBe(sq);
    expect(squareName(0)).toBe("a1");
    expect(squareName(63)).toBe("h8");
    expect(parseSquare("e4")).toBe(28);
  });

  it("rejects malformed names", () => {
    for (const bad of ["", "i1", "a9", "a0", "e44", "E4"]) expect(parseSquare(bad)).toBeNull();
  });
});

describe("parsePlacement", () => {
  it("reads the start position", () => {
    const b = parsePlacement(START_FEN);
    expect(b[parseSquare("e1")!]).toEqual({ color: "white", type: "K" });
    expect(b[parseSquare("d8")!]).toEqual({ color: "black", type: "Q" });
    expect(b[parseSquare("a2")!]).toEqual({ color: "white", type: "P" });
    expect(b[parseSquare("e4")!]).toBeNull();
    expect(b.filter(Boolean)).toHaveLength(32);
  });

  it("rejects broken placements", () => {
    expect(() => parsePlacement("8/8/8 w - - 0 1")).toThrow();
    expect(() => parsePlacement("9/8/8/8/8/8/8/8 w - - 0 1")).toThrow();
    expect(() => parsePlacement("ppppppppp/8/8/8/8/8/8/8 w - - 0 1")).toThrow();
    expect(() => parsePlacement("x7/8/8/8/8/8/8/8 w - - 0 1")).toThrow();
  });

  it("finds kings", () => {
    const b = parsePlacement("8/8/8/4k3/8/8/8/K7 w - - 0 1");
    expect(kingSquare(b, "white")).toBe(parseSquare("a1"));
    expect(kingSquare(b, "black")).toBe(parseSquare("e5"));
  });
});

describe("UCI moves", () => {
  it("parses moves and promotions", () => {
    expect(parseUci("e2e4")).toEqual({ from: 12, to: 28, promotion: null });
    expect(parseUci("e7e8q")).toEqual({ from: 52, to: 60, promotion: "Q" });
    expect(parseUci("e7e8k")).toBeNull();
    expect(parseUci("e2")).toBeNull();
    expect(parseUci("e2e4qq")).toBeNull();
  });

  it("filters legal moves by origin and destination", () => {
    const legal = ["e2e4", "e2e3", "g1f3", "a7a8q", "a7a8r", "a7a8b", "a7a8n", "a7b8q"];
    expect(movesFrom(legal, parseSquare("e2")!)).toEqual(["e2e4", "e2e3"]);
    expect(movesBetween(legal, parseSquare("g1")!, parseSquare("f3")!)).toEqual(["g1f3"]);
    expect(movesBetween(legal, parseSquare("a7")!, parseSquare("a8")!)).toHaveLength(4);
    expect(movesBetween(legal, parseSquare("e2")!, parseSquare("e5")!)).toEqual([]);
  });
});
