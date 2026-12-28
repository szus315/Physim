import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const rootDir = path.dirname(fileURLToPath(import.meta.url));

export default defineConfig({
  plugins: [react()],
  root: path.resolve(rootDir, 'src/renderer'),
  base: './',
  build: {
    outDir: path.resolve(rootDir, 'dist'),
    emptyOutDir: true,
    rollupOptions: {
      input: {
        main: path.resolve(rootDir, 'src/renderer/index.html'),
        rendererBench: path.resolve(rootDir, 'src/renderer/renderer-bench.html'),
        renderCoordsTest: path.resolve(rootDir, 'src/renderer/render-coords-test.html'),
      },
    },
  },
  server: {
    port: 5173,
    strictPort: true,
  },
});
