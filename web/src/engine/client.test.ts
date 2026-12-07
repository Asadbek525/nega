import { describe, expect, it } from "vitest";
import { CancelledError, EngineClient } from "./client";
import type { Request, Response, SearchInfo } from "./protocol";

/** Stands in for the engine worker: records requests, replies on demand. */
class FakeWorker {
  sent: Request[] = [];
  terminated = false;
  private listeners: ((e: MessageEvent<Response>) => void)[] = [];

  addEventListener(type: string, fn: (e: MessageEvent<Response>) => void): void {
    if (type === "message") this.listeners.push(fn);
  }
  postMessage(req: Request): void {
    this.sent.push(req);
  }
  terminate(): void {
    this.terminated = true;
  }
  reply(msg: Response): void {
    for (const fn of this.listeners) fn({ data: msg } as MessageEvent<Response>);
  }
}

function setup() {
  const workers: FakeWorker[] = [];
  const client = new EngineClient(() => {
    const w = new FakeWorker();
    workers.push(w);
    return w as unknown as Worker;
  });
  return { client, workers };
}

const info: SearchInfo = { depth: 1, nodes: 20, time_ms: 0, score: { cp: 30 }, pv: [], pv_san: [] };
const params = { depth: 3, movetimeMs: 0, noiseCp: 0, seed: 1 };

describe("EngineClient", () => {
  it("resolves ready with the engine version", async () => {
    const { client, workers } = setup();
    workers[0]!.reply({ kind: "ready", version: "Nega 0.4.0" });
    await expect(client.ready).resolves.toBe("Nega 0.4.0");
  });

  it("matches replies to requests by id", async () => {
    const { client, workers } = setup();
    const w = workers[0]!;
    const a = client.position("fen", []);
    const b = client.explain();
    const [ra, rb] = w.sent;
    expect(ra).toMatchObject({ kind: "position", fen: "fen", moves: [] });
    expect(rb).toMatchObject({ kind: "explain" });
    w.reply({ kind: "result", id: rb!.id, value: "explained" });
    w.reply({ kind: "error", id: ra!.id, error: "invalid FEN: fen" });
    await expect(b).resolves.toBe("explained");
    await expect(a).rejects.toThrow("invalid FEN");
    expect(client.busy).toBe(false);
  });

  it("streams search iterations to the caller", async () => {
    const { client, workers } = setup();
    const w = workers[0]!;
    const seen: SearchInfo[] = [];
    const done = client.search(params, (i) => seen.push(i));
    const id = w.sent[0]!.id;
    w.reply({ kind: "info", id, info });
    w.reply({ kind: "info", id, info: { ...info, depth: 2 } });
    w.reply({ kind: "result", id, value: { bestmove: "e2e4" } });
    await expect(done).resolves.toEqual({ bestmove: "e2e4" });
    expect(seen.map((i) => i.depth)).toEqual([1, 2]);
  });

  it("cancel terminates the worker, rejects in-flight requests and respawns", async () => {
    const { client, workers } = setup();
    const old = workers[0]!;
    const search = client.search(params);
    client.cancel();
    await expect(search).rejects.toBeInstanceOf(CancelledError);
    expect(old.terminated).toBe(true);
    expect(workers).toHaveLength(2);

    // A late reply from the dead worker is ignored; the new one works.
    old.reply({ kind: "result", id: old.sent[0]!.id, value: "stale" });
    const next = client.explain();
    const fresh = workers[1]!;
    fresh.reply({ kind: "result", id: fresh.sent[0]!.id, value: "fresh" });
    await expect(next).resolves.toBe("fresh");
  });

  it("cancel is a no-op when idle", () => {
    const { client, workers } = setup();
    client.cancel();
    expect(workers).toHaveLength(1);
    expect(workers[0]!.terminated).toBe(false);
  });
});
