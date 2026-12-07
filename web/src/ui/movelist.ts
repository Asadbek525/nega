// Numbered move list in SAN.

import type { Color } from "../engine/protocol";
import { moveRows } from "../game";

export function renderMoves(
  el: HTMLElement,
  sans: string[],
  start: Color,
  firstMoveNumber: number,
): void {
  const rows = moveRows(sans, start, firstMoveNumber);
  const lastIndex = sans.length - 1;
  let index = 0;
  const items = rows.map((row) => {
    const li = document.createElement("li");
    const num = document.createElement("span");
    num.className = "move-number";
    num.textContent = `${row.number}.`;
    li.append(num);
    for (const san of [row.white, row.black]) {
      const span = document.createElement("span");
      span.className = "move";
      if (san === null) {
        span.textContent = row.white === null ? "…" : "";
      } else {
        span.textContent = san;
        if (index === lastIndex) span.classList.add("current");
        index++;
      }
      li.append(span);
    }
    return li;
  });
  el.replaceChildren(...items);
  el.scrollTop = el.scrollHeight;
}
