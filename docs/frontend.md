# Operations console (Phase 4)

Code: `frontend/src/`. React 19 + TypeScript 7 + Vite 8, with CesiumJS 1.147 for the globe and
Zod for runtime validation of API responses.

## 1. Principles

- **Every position on screen comes from the API.** The console never propagates, extrapolates
  or interpolates orbits. The globe draws `/positions` points (ITRF km → m, nothing else) and
  `/ground-track` vertices.
- **Nothing unvalidated is rendered.** Every response is parsed with a Zod schema
  (`api/schemas.ts`). A malformed response is an error that is shown, never displayed data.
  The columnar `/positions` schema also checks that all its arrays have the same length.
- **Provenance and quality are always visible.** The header notice ("not live spacecraft
  telemetry"), a freshness badge with signed element age on every satellite, the
  `computed.method` and Earth-orientation notes under every position, an explicit "SGP4
  reports decayed" instead of a position, and source, fetch time and hash for every element
  set.

## 2. Structure

| Module | Role |
|---|---|
| `api/schemas.ts`, `api/client.ts` | Zod schemas mirroring `backend/.../api/schemas.py`; one `getJson` that validates |
| `hooks/usePolling.ts` | Polling with abort-on-supersede, pause while the tab is hidden, last good data kept on error |
| `components/CatalogOverview` | Objects tracked, freshness distribution, last fetch per provider group |
| `components/SatelliteSearch` | Debounced search (name, NORAD ID, designator); with an empty query, the most recently updated element sets |
| `components/SatellitePanel` | Identity, freshness, calculated position (2 s poll), mean elements, SGP4 mean-orbit summary, provenance |
| `globe/GlobeView` | The only Cesium module (lazy-loaded) |
| `globe/model.ts`, `trackWindow.ts`, `format.ts` | Pure, unit-tested helpers |

**Globe.** It uses Cesium's bundled **Natural Earth II** imagery, served from `/cesium/`, and
no Cesium ion account or token (`Ion.defaultAccessToken` is cleared so accidental ion use
fails loudly). Satellites are a `PointPrimitiveCollection` (one GPU point each) updated in
place every 5 s. The selected satellite's Earth-fixed trajectory (at true height) and ground
track are drawn with a `PolylineCollection` through the API's points, covering half an
orbit back and one orbit ahead. Selecting flies the camera to the satellite once per
selection. `requestRenderMode` re-renders only on change.

## 3. Verification

**Unit and component tests (Vitest, 45).** Schemas, client, pure helpers, and the full `App`
with the globe stubbed: catalogue count, search → select → panel, and a decayed object shown
without a position.

**API contract.** `scripts/export_api_fixtures.py` records real backend responses (fixture
data, fixed clock) into `frontend/src/test/fixtures/`. The frontend tests validate every one
against the Zod schemas, and `backend/tests/test_api_contract.py` fails if the recorded
fixtures no longer match the API. Floats are compared to 12 significant digits, because
UCRT and glibc differ in the last ulps of `sin`/`cos`.

**Headless browser, end to end (2026-11-29).** Production build (`vite preview`) against the
real backend on the live CelesTrak catalogue (17 056 objects), driven by Playwright in
headless Chromium with software WebGL (SwiftShader):

| Check | Result |
|---|---|
| Globe renders the full catalogue | 17 055 points, Natural Earth II imagery, GEO ring visible; "1 not placed by SGP4" |
| Failed requests | 0 |
| Console | only SwiftShader "GPU stall due to ReadPixels" performance warnings (from software rendering of Cesium's picking) |
| Search → select ISS | panel shows position, elements, 92.93 min period, 413/423 km, provenance; camera flies to it |
| Trajectory and ground track | drawn through the selected marker (which confirms `/positions` and `/ground-track` agree) |
| Positions poll | advances every ~5 s |

Defects this found and fixed (none were visible to the unit tests, which stub the globe):
- **Cesium runtime copied to the wrong path** (`dist/cesium/node_modules/...`). vite-plugin-
  static-copy v4 keeps source paths, so `rename: { stripBase: 4 }` was needed.
- **Main thread blocked for seconds per poll.** Each update re-parsed 17 000 CSS colours and
  re-highlighted every point. Now there are three cached colours, colour writes only when
  freshness changes, and O(1) selection updates. Measured over 30 s: long tasks 8.9 s → 5.4 s,
  longest 1.1 s → 0.48 s, frame gaps > 1 s 8 → 1.
- **Selected satellite could be off-screen**, on the far side of the globe. Fixed with a camera
  fly-to on selection.
- **Track lines not drawn** via the Entity API, although the entities were valid and shown.
  Replaced with the synchronous `PolylineCollection` primitive, which was verified to render.

## 4. Known limitations

- The remaining main-thread load was measured under *software* WebGL. Real GPU performance
  was not measured here.
- Cesium is 4.2 MB (1.1 MB gzipped), loaded lazily after the console shell.
- Observer analysis (passes, visibility) is Phase 5.
