# AstroVision

A platform for tracking satellites and analysing their orbits: a C++20 SGP4 orbital engine, a
Python/FastAPI backend, and a React + CesiumJS operations console.

> **Data notice:** positions shown by AstroVision are **calculated** from publicly available
> General Perturbations (GP) orbital elements using SGP4. They are **not** live spacecraft
> telemetry. Accuracy degrades with the age of the element set; every result reports the
> element epoch.

## Repository layout
| Path | Contents |
|---|---|
| `engine/` | C++20 orbital engine (`astrovision_core`), GoogleTest suite, pybind11 bindings |
| `backend/` | FastAPI service: ingestion, storage, REST API |
| `frontend/` | Vite + React + TypeScript console (CesiumJS) |
| `docs/` | Architecture, ADRs, mathematical notes |
| `docker/`, `compose.yaml` | Container images (API, nginx console) and the single-host deployment |
| `scripts/` | Developer helpers (`dev-env.ps1`, `generate-stubs.ps1`), fixture generators, the deployment smoke test |

## Status
- **Phase 1 (foundation):** complete.
- **Phase 2 (orbital engine):** complete. Vallado's reference SGP4 is integrated and
  passes the official verification suite at the oracles' printed precision
  (`docs/math/sgp4-verification.md`). TEME → Earth-fixed (ITRF) transforms are validated
  against the paper's Appendix C and against Skyfield (`docs/math/frames.md`). WGS-84
  geodetic coordinates and observer look angles (azimuth, elevation, range, range-rate) are
  exact to round-off and agree with Skyfield to ~1e-13 rad (`docs/math/geodesy-topocentric.md`).
  CCSDS OMM parsing is validated against the same element sets in TLE form
  (`docs/math/omm.md`).
- **Phase 3 (data and backend):** complete. CelesTrak OMM ingestion with per-record
  validation, provenance, deduplication and a persisted rate limit; SQLite storage;
  freshness labelling; a REST API for catalogue search, states, ground tracks, look angles
  and positions (`docs/backend.md`).
- **Phase 4 (operations console):** complete. A CesiumJS globe showing the full live
  catalogue (~17 000 objects, offline imagery, no ion token), search, a satellite panel,
  trajectory and ground track, with every response validated and labelled as calculated.
  Verified end to end in a headless browser (`docs/frontend.md`).
- **Phase 5 (observer analysis):** complete. Sun position, Earth-shadow test, pass prediction
  (every local maximum refined, so grazing passes shorter than the search step are found;
  rise/set to 1 ms) and optical visibility, plus a whole-catalogue "overhead now" view.
  Cross-checked against Skyfield and JPL DE421: identical pass sequences at four sites,
  rise/set within 0.27 s, Sun direction within 0.0094° (`docs/math/observer.md`).
- **Phase 6 (deployment and operations):** complete. Two images, an nginx console with an
  API reverse proxy, and the API with the compiled engine. Compose runs them with a single
  ingestion worker: read-only, non-root containers, a strict Content-Security-Policy and a
  GET-only, rate-limited proxy. Operator commands: `schedule`, `import`, verified online
  `backup`. A CI job builds the images and checks that the Linux container's results are
  bit-identical to the committed fixtures, which were produced on Windows. Runbook:
  `docs/operations.md`.

## Run it (Docker)
```sh
docker compose up -d --build        # console at http://localhost:8080
```
The ingestion worker loads the CelesTrak `active`, `visual` and `stations` groups on first
start and keeps them current (one fetch per group every 2 h at most). Configuration, security,
monitoring, backup and upgrades are covered in [`docs/operations.md`](docs/operations.md).

## Prerequisites
- **Windows:** Visual Studio 2022 Build Tools, *Desktop development with C++* workload
  (the Python extension must be built with MSVC to match python.org CPython).
  **Linux:** gcc ≥ 13.
- [uv](https://docs.astral.sh/uv/), then `uv tool install cmake` and `uv tool install ninja`
- Node.js ≥ 22, Git

## Development quick start
```powershell
# Python environment: builds the C++ extension and installs engine + backend (one .venv)
uv sync --all-packages
uv run pytest                                   # binding + backend tests

# Fetch real orbital data from CelesTrak (rate-limited to once per 2 h per group)
uv run astrovision ingest stations visual
uv run astrovision status

# Run the stack
uv run uvicorn --factory astrovision_api.main:create_app --reload --port 8000
cd frontend; npm ci; npm run dev                # http://localhost:5173
```

### C++ engine on its own
```powershell
. .\scripts\dev-env.ps1                          # Windows: enter the x64 MSVC environment
cd engine
cmake --preset msvc-debug; cmake --build --preset msvc-debug; ctest --preset msvc-debug
# Linux: use the gcc-debug / gcc-release presets
```

### Checks (same as CI)
| Area | Commands |
|---|---|
| C++ | `ctest --preset <preset>`, warnings are errors |
| Python | `uv run ruff format --check engine/python engine/tests/python backend scripts`, `uv run ruff check …`, `uv run mypy engine/python/astrovision_engine engine/tests/python backend/src backend/tests scripts/smoke_test.py`, `uv run pytest` |
| Containers | `docker compose up -d --wait api web`, import the fixture, `python scripts/smoke_test.py http://127.0.0.1:8080` (`docs/operations.md` §11) |
| Frontend | `npm run lint`, `npm run typecheck`, `npm test`, `npm run build` |

After changing `engine/bindings/`, run `.\scripts\generate-stubs.ps1` to refresh the type stub
(CI fails if it is stale).

## Acknowledgements
SGP4: Vallado, D. A., Crawford, P., Hujsak, R., Kelso, T. S., *Revisiting Spacetrack
Report #3*, AIAA 2006-6753 (2006), <https://celestrak.org/publications/AIAA/2006-6753/>.
The reference C++ implementation is vendored unmodified in `engine/third_party/vallado_sgp4/`.

## Data sources
Orbital elements: [CelesTrak](https://celestrak.org) GP data (OMM JSON). Please respect
CelesTrak's usage policy. AstroVision does not re-fetch a group more often than its ~2 h
update cadence.
