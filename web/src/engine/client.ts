// Promise-based front for the engine worker.

import type {
  Explain,
  GameState,
  Request,
  Response,
  SearchInfo,
  SearchParams,
  SearchResult,
} from "./protocol";

/** Rejection reason of requests dropped by EngineClient.cancel(). */
export class CancelledError extends Error {
  constructor() {
    super("engine request cancelled");
    this.name = "CancelledError";
  }
}

interface Pending {
  resolve: (value: unknown) => void;
  reject: (reason: Error) => void;
  onInfo?: (info: SearchInfo) => void;
}

// Distributes Request over its union members so each keeps its own fields.
type RequestBody = Request extends infer R ? (R extends Request ? Omit<R, "id"> : never) : never;

export class EngineClient {
  private worker!: Worker;
  private pending = new Map<number, Pending>();
  private nextId = 1;
  /** Engine name and version, once the WebAssembly module has loaded. */
  ready!: Promise<string>;

  constructor(private readonly createWorker: () => Worker) {
    this.spawn();
  }

  /** Sets the game (start FEN + moves) and returns its state. */
  position(fen: string, moves: string[]): Promise<GameState> {
    return this.request({ kind: "position", fen, moves }) as Promise<GameState>;
  }

  /** Evaluation breakdown of the position last set with position(). */
  explain(): Promise<Explain> {
    return this.request({ kind: "explain" }) as Promise<Explain>;
  }

  /** Searches the position last set; `onInfo` gets every iteration. */
  search(params: SearchParams, onInfo?: (info: SearchInfo) => void): Promise<SearchResult> {
    return this.request({ kind: "search", params }, onInfo) as Promise<SearchResult>;
  }

  /** True while any request is outstanding. */
  get busy(): boolean {
    return this.pending.size > 0;
  }

  /**
   * Abandons everything in flight (typically a search): the worker is
   * terminated and replaced, and outstanding requests reject with
   * CancelledError. The new engine starts empty, which is fine because
   * every caller sends the full game with position() first.
   */
  cancel(): void {
    if (!this.busy) return;
    this.worker.terminate();
    const dropped = [...this.pending.values()];
    this.pending.clear();
    for (const p of dropped) p.reject(new CancelledError());
    this.spawn();
  }

  dispose(): void {
    this.worker.terminate();
    for (const p of this.pending.values()) p.reject(new CancelledError());
    this.pending.clear();
  }

  private spawn(): void {
    const worker = this.createWorker();
    this.worker = worker;
    this.ready = new Promise((resolve, reject) => {
      worker.addEventListener("error", (e) => reject(new Error(e.message)), { once: true });
      worker.addEventListener("message", (e: MessageEvent<Response>) => {
        if (e.data.kind === "ready") resolve(e.data.version);
      });
    });
    worker.addEventListener("message", (e: MessageEvent<Response>) => this.onMessage(e.data));
  }

  private onMessage(msg: Response): void {
    if (msg.kind === "ready") return;
    const p = this.pending.get(msg.id);
    if (!p) return; // a reply for a request that was cancelled
    if (msg.kind === "info") {
      p.onInfo?.(msg.info);
      return;
    }
    this.pending.delete(msg.id);
    if (msg.kind === "result") p.resolve(msg.value);
    else p.reject(new Error(msg.error));
  }

  private request(body: RequestBody, onInfo?: (info: SearchInfo) => void): Promise<unknown> {
    const id = this.nextId++;
    return new Promise((resolve, reject) => {
      this.pending.set(id, { resolve, reject, onInfo });
      this.worker.postMessage({ ...body, id } as Request);
    });
  }
}

/** The real engine: a module worker running the WebAssembly build. */
export function createEngine(): EngineClient {
  return new EngineClient(
    () => new Worker(new URL("./worker.ts", import.meta.url), { type: "module" }),
  );
}
