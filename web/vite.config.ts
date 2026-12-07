import { fileURLToPath } from "node:url";
import { defineConfig } from "vite";

export default defineConfig({
  // Relative asset URLs, so the build works from any GitHub Pages sub-path.
  base: "./",
  resolve: {
    alias: {
      // Emscripten output, produced by `npm run build:wasm` (not committed).
      "nega-wasm": fileURLToPath(new URL("./src/wasm/nega.js", import.meta.url)),
    },
  },
  worker: { format: "es" },
  build: { target: "es2022" },
});
