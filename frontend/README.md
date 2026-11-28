# AstroVision Console (frontend)

React 19 + TypeScript 7 + Vite 8. CesiumJS arrives in Phase 4.

| Command | Purpose |
|---|---|
| `npm run dev` | Dev server on :5173; `/api` is proxied to the backend on :8000 (override with `ASTROVISION_BACKEND_URL`) |
| `npm test` | Vitest + Testing Library (jsdom) |
| `npm run lint` | oxlint, warnings are errors |
| `npm run typecheck` | `tsc -b` (strict, `noUncheckedIndexedAccess`, `exactOptionalPropertyTypes`) |
| `npm run build` | Type-check and production build to `dist/` |

API responses are validated at runtime (see `src/api/`) before they are rendered.
