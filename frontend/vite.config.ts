/// <reference types="vitest/config" />
import react from '@vitejs/plugin-react'
import { defineConfig } from 'vite'
import { viteStaticCopy } from 'vite-plugin-static-copy'

// The backend (uvicorn) runs on :8000 in development; proxying /api keeps the browser on a
// single origin, so no CORS round-trips during local work.
const BACKEND_URL = process.env.ASTROVISION_BACKEND_URL ?? 'http://127.0.0.1:8000'

// CesiumJS loads its Workers, Assets (incl. the offline Natural Earth II imagery), ThirdParty
// code and Widgets CSS at runtime from CESIUM_BASE_URL, so they are copied into the build.
const CESIUM_SOURCE = 'node_modules/cesium/Build/Cesium'
const CESIUM_BASE_URL = '/cesium/'

export default defineConfig({
  plugins: [
    react(),
    viteStaticCopy({
      targets: ['Workers', 'ThirdParty', 'Assets', 'Widgets'].map((dir) => ({
        src: `${CESIUM_SOURCE}/${dir}`,
        dest: 'cesium',
        // v4 keeps the source path; strip node_modules/cesium/Build/Cesium so the output is
        // cesium/Workers, cesium/Assets, ... as CESIUM_BASE_URL expects.
        rename: { stripBase: 4 },
      })),
    }),
  ],
  define: {
    CESIUM_BASE_URL: JSON.stringify(CESIUM_BASE_URL),
  },
  server: {
    port: 5173,
    strictPort: true,
    proxy: {
      '/api': { target: BACKEND_URL, changeOrigin: true },
    },
  },
  build: {
    // Cesium is one large module; it is loaded lazily, separately from the console's code.
    chunkSizeWarningLimit: 6000,
  },
  test: {
    environment: 'jsdom',
    setupFiles: ['./src/test/setup.ts'],
    restoreMocks: true,
    unstubGlobals: true,
  },
})
