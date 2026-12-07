// Types for the Emscripten-generated module factory (src/wasm/nega.js,
// aliased as "nega-wasm" in vite.config.ts). Only what the worker uses.
declare module "nega-wasm" {
  export interface NegaModule {
    cwrap(name: string, returnType: "string", argTypes: string[]): (...args: unknown[]) => string;
    cwrap(name: string, returnType: "number", argTypes: string[]): (...args: unknown[]) => number;
  }

  export interface NegaModuleOptions {
    /** Called with one JSON line per completed search iteration. */
    onInfo?: (json: string) => void;
  }

  export default function createNega(options?: NegaModuleOptions): Promise<NegaModule>;
}
