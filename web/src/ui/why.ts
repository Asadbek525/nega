// The "Why?" panel: the engine's static evaluation of the current position,
// broken into its named terms. A plain-English summary on top, then one
// diverging bar per term (right = good for White, left = good for Black);
// a term expands to show both colours' middlegame/endgame values.

import type { Explain, ExplainTerm } from "../engine/protocol";
import { formatCp } from "../chess/score";
import { TERM_HELP, phaseText, summarize } from "../explain/summary";

/** Bars are scaled to the largest term, but never to less than this. */
const MIN_SCALE_CP = 50;

export class WhyPanel {
  private readonly expanded = new Set<string>();
  private last: Explain | null = null;

  constructor(private readonly el: HTMLElement) {}

  render(e: Explain): void {
    this.last = e;
    const scale = Math.max(MIN_SCALE_CP, ...e.terms.map((t) => Math.abs(t.net)));

    const total = this.el.querySelector<HTMLElement>(".why-total")!;
    total.textContent = formatCp(e.score_white);
    total.title = "Static evaluation, White's point of view";

    this.el.querySelector(".why-summary")!.textContent = summarize(e);

    const list = this.el.querySelector(".terms")!;
    list.replaceChildren(...e.terms.map((t) => this.term(t, scale)));

    const sum = e.terms.reduce((s, t) => s + t.net, 0);
    this.el.querySelector(".why-foot")!.textContent =
      `${phaseText(e.phase, e.max_phase)}. The terms add up to ${formatCp(sum)}, the evaluation ` +
      "before any search; the engine score above also looks ahead.";
  }

  private term(t: ExplainTerm, scale: number): HTMLLIElement {
    const li = document.createElement("li");
    li.className = "term";
    if (t.net === 0) li.classList.add("zero");

    const row = document.createElement("button");
    row.type = "button";
    row.className = "term-row";
    const open = this.expanded.has(t.id);
    row.setAttribute("aria-expanded", String(open));
    row.title = TERM_HELP[t.id] ?? "";

    const label = document.createElement("span");
    label.className = "term-label";
    label.textContent = t.label;

    const bar = document.createElement("span");
    bar.className = "term-bar";
    bar.setAttribute("aria-hidden", "true");
    const fill = document.createElement("span");
    fill.className = `term-fill ${t.net >= 0 ? "white" : "black"}`;
    fill.style.width = `${((Math.abs(t.net) / scale) * 50).toFixed(1)}%`;
    bar.append(fill);

    const value = document.createElement("span");
    value.className = "term-value";
    value.textContent = t.net === 0 ? "0" : formatCp(t.net);

    row.append(label, bar, value);
    row.addEventListener("click", () => {
      if (this.expanded.has(t.id)) this.expanded.delete(t.id);
      else this.expanded.add(t.id);
      if (this.last) this.render(this.last);
    });
    li.append(row);

    if (open) li.append(this.details(t));
    return li;
  }

  private details(t: ExplainTerm): HTMLDivElement {
    const div = document.createElement("div");
    div.className = "term-details";
    const help = document.createElement("p");
    help.textContent = TERM_HELP[t.id] ?? "";
    div.append(help);

    const table = document.createElement("table");
    table.innerHTML =
      "<thead><tr><th></th><th>Middlegame</th><th>Endgame</th><th>Blended</th></tr></thead>";
    const body = document.createElement("tbody");
    for (const side of ["white", "black"] as const) {
      const tr = document.createElement("tr");
      const v = t[side];
      for (const cell of [side === "white" ? "White" : "Black", v.mg, v.eg, v.value]) {
        const td = document.createElement("td");
        td.textContent = String(cell);
        tr.append(td);
      }
      body.append(tr);
    }
    table.append(body);
    const note = document.createElement("p");
    note.className = "muted";
    note.textContent =
      "Centipawns, each colour from its own point of view; blended by game phase. " +
      `Net: ${t.white.value} − ${t.black.value} = ${t.net}.`;
    div.append(table, note);
    return div;
  }
}
