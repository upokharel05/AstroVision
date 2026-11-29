# AstroVision Console (frontend)

React 19 + TypeScript 7 + Vite 8 + CesiumJS. See `docs/frontend.md` for design and
verification.

| Command | Purpose |
|---|---|
| `npm run dev` | Dev server on :5173; `/api` is proxied to the backend on :8000 (override with `ASTROVISION_BACKEND_URL`) |
| `npm test` | Vitest + Testing Library (jsdom; the Cesium globe is stubbed) |
| `npm run lint` | oxlint, warnings are errors |
| `npm run typecheck` | `tsc -b` (strict, `noUncheckedIndexedAccess`, `exactOptionalPropertyTypes`) |
| `npm run build` | Type-check and production build to `dist/` (Cesium runtime copied to `dist/cesium/`) |
| `npx vite preview --host 127.0.0.1` | Serve the production build (with the same `/api` proxy) |

API responses are validated at runtime with Zod (`src/api/schemas.ts`). The test fixtures in
`src/test/fixtures/` are real backend responses recorded by `scripts/export_api_fixtures.py`;
`backend/tests/test_api_contract.py` keeps them current.
