// Chessboard view: draws a position and turns clicks or drags into UCI
// moves. It knows no chess rules; which moves are allowed comes from the
// engine's legal-move list. Pointer events cover mouse, pen and touch.

import type { Color } from "../engine/protocol";
import {
  type Piece,
  type PieceType,
  type Square,
  fileOf,
  kingSquare,
  movesBetween,
  movesFrom,
  parsePlacement,
  parseUci,
  rankOf,
  squareName,
} from "../chess/board";

export interface BoardPosition {
  fen: string;
  /** Legal moves (UCI) for the side to move; [] when nobody may move. */
  legal: string[];
  lastMove: string | null;
  inCheck: boolean;
  /** Whether the user may move now (it is their turn and the game is on). */
  interactive: boolean;
}

const PIECE_NAMES: Record<PieceType, string> = {
  K: "king",
  Q: "queen",
  R: "rook",
  B: "bishop",
  N: "knight",
  P: "pawn",
};

function pieceUrl(p: Piece): string {
  return `${import.meta.env.BASE_URL}pieces/${p.color === "white" ? "w" : "b"}${p.type}.svg`;
}

export class BoardView {
  private readonly el: HTMLDivElement;
  private orientation: Color = "white";
  private pos: BoardPosition | null = null;
  private board: (Piece | null)[] = [];
  private selected: Square | null = null;
  private drag: { from: Square; ghost: HTMLImageElement; pointerId: number } | null = null;
  private promotion: HTMLDivElement | null = null;

  constructor(
    root: HTMLElement,
    private readonly onMove: (uci: string) => void,
  ) {
    this.el = document.createElement("div");
    this.el.className = "board";
    this.el.setAttribute("role", "grid");
    this.el.setAttribute("aria-label", "Chessboard");
    root.append(this.el);

    this.el.addEventListener("pointerdown", (e) => this.onPointerDown(e));
    window.addEventListener("pointermove", (e) => this.onPointerMove(e));
    window.addEventListener("pointerup", (e) => this.onPointerUp(e));
    window.addEventListener("pointercancel", () => this.endDrag());
    window.addEventListener("keydown", (e) => {
      if (e.key === "Escape") this.clearSelection();
    });
  }

  setPosition(pos: BoardPosition): void {
    this.pos = pos;
    this.board = parsePlacement(pos.fen);
    this.selected = null;
    this.endDrag();
    this.closePromotion();
    this.render();
  }

  setOrientation(color: Color): void {
    this.orientation = color;
    this.render();
  }

  getOrientation(): Color {
    return this.orientation;
  }

  private turn(): Color {
    return this.pos?.fen.split(" ")[1] === "b" ? "black" : "white";
  }

  /** Squares in display order: top-left to bottom-right. */
  private displayOrder(): Square[] {
    const order: Square[] = [];
    for (let row = 0; row < 8; row++) {
      for (let col = 0; col < 8; col++) {
        order.push(
          this.orientation === "white" ? (7 - row) * 8 + col : row * 8 + (7 - col),
        );
      }
    }
    return order;
  }

  private render(): void {
    if (!this.pos) return;
    const last = this.pos.lastMove ? parseUci(this.pos.lastMove) : null;
    const checked = this.pos.inCheck ? kingSquare(this.board, this.turn()) : null;
    const targets = new Set(
      this.selected === null
        ? []
        : movesFrom(this.pos.legal, this.selected).map((m) => parseUci(m)!.to),
    );

    const squares = this.displayOrder().map((sq, i) => {
      const cell = document.createElement("div");
      const piece = this.board[sq] ?? null;
      cell.className = `sq ${(fileOf(sq) + rankOf(sq)) % 2 ? "light" : "dark"}`;
      cell.dataset.square = String(sq);
      cell.setAttribute("role", "gridcell");
      cell.setAttribute(
        "aria-label",
        piece ? `${squareName(sq)}, ${piece.color} ${PIECE_NAMES[piece.type]}` : squareName(sq),
      );
      if (last && (sq === last.from || sq === last.to)) cell.classList.add("last");
      if (sq === this.selected) cell.classList.add("selected");
      if (sq === checked) cell.classList.add("check");
      if (targets.has(sq)) cell.classList.add(piece ? "target-capture" : "target");

      // Coordinates along the bottom row and the left column.
      if (i >= 56) cell.append(this.coord("file", "abcdefgh"[fileOf(sq)]!));
      if (i % 8 === 0) cell.append(this.coord("rank", String(rankOf(sq) + 1)));

      if (piece) {
        const img = document.createElement("img");
        img.className = "piece";
        img.src = pieceUrl(piece);
        img.alt = "";
        img.draggable = false;
        if (this.drag?.from === sq) img.classList.add("dragging");
        cell.append(img);
      }
      return cell;
    });
    this.el.replaceChildren(...squares);
    if (this.promotion) this.el.append(this.promotion);
  }

  private coord(kind: "file" | "rank", text: string): HTMLSpanElement {
    const span = document.createElement("span");
    span.className = `coord ${kind}`;
    span.textContent = text;
    span.setAttribute("aria-hidden", "true");
    return span;
  }

  private squareAt(x: number, y: number): Square | null {
    const hit = document.elementFromPoint(x, y)?.closest<HTMLElement>("[data-square]");
    return hit && this.el.contains(hit) ? Number(hit.dataset.square) : null;
  }

  private canPickUp(sq: Square): boolean {
    const piece = this.board[sq];
    return !!this.pos?.interactive && !!piece && piece.color === this.turn();
  }

  private onPointerDown(e: PointerEvent): void {
    if (e.button !== 0 || !this.pos) return;
    if (this.promotion) {
      this.clearSelection(); // clicking the board cancels the picker
      return;
    }
    const sq = this.squareAt(e.clientX, e.clientY);
    if (sq === null) return;

    // Second click of click-to-move.
    if (this.selected !== null && sq !== this.selected && !this.canPickUp(sq)) {
      this.tryMove(this.selected, sq);
      return;
    }
    if (!this.canPickUp(sq)) {
      this.clearSelection();
      return;
    }

    e.preventDefault();
    this.selected = sq;
    const ghost = document.createElement("img");
    ghost.className = "piece ghost";
    ghost.src = pieceUrl(this.board[sq]!);
    ghost.alt = "";
    const size = this.el.getBoundingClientRect().width / 8;
    ghost.style.width = ghost.style.height = `${size}px`;
    document.body.append(ghost);
    this.drag = { from: sq, ghost, pointerId: e.pointerId };
    this.moveGhost(e);
    this.render();
  }

  private onPointerMove(e: PointerEvent): void {
    if (this.drag && e.pointerId === this.drag.pointerId) this.moveGhost(e);
  }

  private moveGhost(e: PointerEvent): void {
    if (!this.drag) return;
    const half = this.drag.ghost.getBoundingClientRect().width / 2;
    this.drag.ghost.style.transform = `translate(${e.clientX - half}px, ${e.clientY - half}px)`;
  }

  private onPointerUp(e: PointerEvent): void {
    if (!this.drag || e.pointerId !== this.drag.pointerId) return;
    const from = this.drag.from;
    const to = this.squareAt(e.clientX, e.clientY);
    this.endDrag();
    if (to !== null && to !== from) {
      this.tryMove(from, to);
    } else {
      this.render(); // dropped back: stay selected for click-to-move
    }
  }

  private endDrag(): void {
    this.drag?.ghost.remove();
    this.drag = null;
  }

  private clearSelection(): void {
    this.selected = null;
    this.closePromotion();
    this.render();
  }

  private tryMove(from: Square, to: Square): void {
    const moves = movesBetween(this.pos?.legal ?? [], from, to);
    if (moves.length === 1) {
      this.selected = null;
      this.onMove(moves[0]!);
    } else if (moves.length > 1) {
      this.openPromotion(to, moves);
    } else {
      this.clearSelection();
    }
  }

  /** Piece picker over the promotion file, queen nearest the board edge. */
  private openPromotion(to: Square, moves: string[]): void {
    const color = this.turn();
    const picker = document.createElement("div");
    picker.className = "promotion";
    picker.setAttribute("role", "dialog");
    picker.setAttribute("aria-label", "Promote to");

    const order = this.displayOrder();
    const col = order.indexOf(to) % 8;
    const fromTop = Math.floor(order.indexOf(to) / 8) === 0;
    picker.style.left = `${col * 12.5}%`;
    picker.style[fromTop ? "top" : "bottom"] = "0";

    for (const type of ["Q", "N", "R", "B"] as const) {
      const uci = moves.find((m) => m.endsWith(type.toLowerCase()));
      if (!uci) continue;
      const btn = document.createElement("button");
      btn.type = "button";
      btn.setAttribute("aria-label", PIECE_NAMES[type]);
      const img = document.createElement("img");
      img.src = pieceUrl({ color, type });
      img.alt = "";
      btn.append(img);
      btn.addEventListener("pointerdown", (e) => e.stopPropagation());
      btn.addEventListener("click", () => {
        this.closePromotion();
        this.selected = null;
        this.onMove(uci);
      });
      picker.append(btn);
    }
    this.closePromotion();
    this.promotion = picker;
    this.render();
    picker.querySelector("button")?.focus();
  }

  private closePromotion(): void {
    this.promotion?.remove();
    this.promotion = null;
  }
}
