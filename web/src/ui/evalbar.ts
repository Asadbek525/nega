// Vertical evaluation bar: White's share grows from White's side of the
// board, so it follows the board when it is flipped.

import type { Color, Score } from "../engine/protocol";
import { formatScore, whiteShare } from "../chess/score";

export class EvalBar {
  private readonly fill: HTMLElement;
  private readonly label: HTMLElement;
  private share = 0.5;

  constructor(private readonly el: HTMLElement) {
    this.fill = el.querySelector(".evalbar-fill")!;
    this.label = el.querySelector(".evalbar-label")!;
    this.render("");
  }

  setScore(score: Score): void {
    this.share = whiteShare(score);
    this.render(formatScore(score));
  }

  /** Final state of a finished game: share 1 = White won, 0.5 = draw. */
  setResult(share: number, text: string): void {
    this.share = share;
    this.render(text);
  }

  reset(): void {
    this.share = 0.5;
    this.render("");
  }

  setOrientation(color: Color): void {
    this.el.classList.toggle("flipped", color === "black");
  }

  private render(text: string): void {
    this.fill.style.height = `${(this.share * 100).toFixed(1)}%`;
    this.label.textContent = text;
    // The number sits at the end of the bar of whoever is better.
    this.label.classList.toggle("on-white", this.share >= 0.5);
    this.el.setAttribute("aria-label", text ? `Evaluation ${text}` : "Evaluation bar");
  }
}
