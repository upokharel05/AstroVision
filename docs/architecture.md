# AstroVision Architecture

AstroVision is a tool for tracking satellites and analysing their orbits. It computes satellite
states from **publicly available General Perturbations (GP) orbital elements** using SGP4.
None of it is spacecraft telemetry, and the system never presents it as telemetry.

## 1. Components

```
 ┌────────────────────┐   HTTP/JSON   ┌───────────────────────────────┐
 │ frontend (React/TS │ ────────────► │ backend (Python / FastAPI)     │
 │ Vite, CesiumJS)    │ ◄──────────── │  api/ services/ ingestion/     │
 └────────────────────┘               │  storage/ (SQLAlchemy+SQLite)  │
                                      │            │ import           │
                                      │            ▼                  │
                                      │  astrovision_engine (pybind11)│
                                      └────────────┬──────────────────┘
                                                   │ links (static)
                                      ┌────────────▼──────────────────┐
                                      │ astrovision_core (C++20)       │
                                      │ time · elements · sgp4 · frames│
                                      │ geodesy · topocentric · passes │
                                      └───────────────────────────────┘
        CelesTrak GP API (OMM JSON) ──► backend/ingestion (only network I/O in the system)
```

| Component | Responsibility | Must not |
|---|---|---|
| `engine/` (`astrovision_core`) | Validating element values, SGP4 propagation, frame transforms, geodesy, look angles, pass search | Do I/O, use the network, keep global mutable state, or log |
| `engine/bindings` (`astrovision_engine._core`) | Convert types between C++ and numpy/Python, map exceptions, release the GIL | Contain orbital math |
| `backend/` | Ingestion, provenance, storage, data freshness, REST API, structured logging | Re-implement orbital math in Python |
| `frontend/` | Operations console: globe, panels, observer analysis | Propagate orbits itself or show any position it didn't get from the API |

## 2. How the C++ engine and Python talk to each other

The engine is a static library. A pybind11 extension module links it. `scikit-build-core`
builds and packages that module as the `astrovision-engine` Python distribution, and the backend
depends on it through a uv path source. `uv sync` in `backend/` runs CMake and installs the module
in editable mode.

Rules for the C++/Python boundary:

- **Batch first.** Each call crosses the boundary once per *batch*, not once per sample. For
  example, `propagate(elements, times: ndarray[float64]) -> ndarray[N, 6]`. A single crossing
  costs about a microsecond, which is small next to a batch.
- **The GIL is released** during long computations, so FastAPI's threadpool can run
  propagations in parallel.
- **Errors:** an invalid input (for example a bad TLE checksum) raises a typed exception
  (`ParseError` → `astrovision_engine.ParseError`). A *physical* SGP4 failure on a sample
  (the satellite has decayed, or eccentricity has left [0, 1)) is returned as a per-sample
  status code, because it is a valid answer for that time, not a programming error.
- **Types:** the engine works internally in SI-adjacent units (km, km/s, radians, two-part
  Julian dates). The Python layer converts to API units (degrees, ISO-8601 UTC) at the HTTP edge,
  and only there.

## 3. Aerospace conventions

### 3.1 Time
- **External:** UTC, ISO-8601, as `datetime` with tzinfo in Python and `std::chrono::sys_time`
  in C++.
- **Internal:** a two-part Julian date `(jd, fraction)`. A single `double` holding a JD near
  2.46 × 10⁶ has a spacing of 2⁻³¹ day ≈ **40 µs**, and precision is lost again whenever values
  are subtracted. Keeping the day and the fraction apart preserves sub-microsecond resolution.
  This is the same split Vallado's SGP4 uses (`jdsatepoch`, `jdsatepochF`).
- **UT1 ≈ UTC**, initially. Earth's rotation angle should be evaluated with UT1, and
  |UT1 − UTC| < 0.9 s. The Earth's surface moves at about 465 m/s at the equator, so this
  approximation puts at most about **420 m** of east-west error on sub-satellite points. A
  later improvement is to add IERS Earth-orientation data (DUT1, xp, yp) through an
  `EarthOrientation` input.

### 3.2 Reference frames
SGP4 outputs its state in **TEME** (True Equator, Mean Equinox). That is a quasi-inertial
frame defined by how the theory was built, not an IAU standard frame. The chain is
implemented in `frames.hpp` and is documented with its validation in `docs/math/frames.md`:

```
TEME ──ROT3(θ)──► PEF ──Wᵀ(x_p, y_p)──► ITRF/ECEF ──► WGS-84 geodetic (φ, λ, h)
                                              └──► topocentric SEZ/ENU ──► az, el, range, range-rate
```

- **θ** = GMST (IAU-1982) on UT1, plus by default the kinematic equation-of-equinoxes
  terms. That follows AIAA 2006-6753 Rev 3, eq. C-1. `TemeEquinox::gmst82` selects the
  Rev 2 / python-sgp4 / Skyfield convention; the two differ by ≤ 0.0027″.
- `ROTn` are **passive** rotations: `r_PEF = ROT3(θ)·r_TEME`.
- **Velocity:** `v_PEF = ROT3(θ)·v_TEME − ω⊕ × r_PEF`, with the inertial rate
  ω⊕ = 7.29211514670698×10⁻⁵·(1 − LOD/86400) rad/s.
- **Earth orientation (DUT1, x_p, y_p, LOD)** are explicit inputs, defaulting to zero. The
  error budget without them is in `docs/math/frames.md` §5; DUT1 dominates (≤ 420 m).
- **TEME → GCRF** (precession and nutation) is not needed for ground tracks or look angles. It
  is a documented gap, to be filled if inertial-frame products are required.
- **ITRF → geodetic** (WGS-84, Bowring's iteration, exact) and **ITRF → topocentric**
  (ENU at the geodetic latitude, giving azimuth, geometric elevation, range and range-rate)
  are in `geodesy.hpp` and `topocentric.hpp`. See `docs/math/geodesy-topocentric.md`.

### 3.3 Earth models
- **WGS-72** constants (μ = 398600.8 km³/s², Rₑ = 6378.135 km, J₂ = 0.001082616) **inside SGP4
  only**. GP elements are fitted with WGS-72, so propagating them with other constants
  introduces errors that no warning will flag.
- **WGS-84** (a = 6378.137 km, f = 1/298.257223563) for all geodetic conversions.

### 3.4 Element validity and freshness
SGP4 accuracy degrades as you propagate further from the element epoch. For LEO the error is
typically about 1 km at epoch and grows by roughly 1–3 km per day. Every API result carries
the element epoch and its age. Initial freshness bands for LEO: **current** ≤ 3 d,
**aging** ≤ 14 d, **stale** > 14 d. Stale elements are shown with a clear marker or refused,
never presented as current. The thresholds will be tuned per orbit regime once real data is
in the system.

### 3.5 Labelling
Every position is labelled: *"Calculated from public GP elements (epoch …), not spacecraft
telemetry."*

## 4. Data ingestion
- **Primary source:** the CelesTrak GP API, in **OMM JSON** format
  (`https://celestrak.org/NORAD/elements/gp.php?GROUP=<group>&FORMAT=json`). OMM is the
  primary format because catalogue numbers above 99999 cannot be written in a standard
  TLE. TLE input is still supported.
- **Etiquette:** CelesTrak updates GP data about every 2 hours. We do not fetch a group more
  often than that, and we cache responses. CelesTrak blocks clients that request too often.
- **Extensibility:** an `ElementProvider` protocol lets other sources (for example
  Space-Track, which needs an account) plug in. Each stored element set records its provider,
  fetch time, epoch and content hash.
- **Bad data:** malformed records are rejected and logged with the reason. They are never
  silently repaired.
- **Implementation** (Phase 3): provider, ingestion service, storage schema, freshness rules
  and REST endpoints are described in `docs/backend.md`.

## 5. Toolchain
| Concern | Tool |
|---|---|
| C++ build | CMake ≥ 3.28 + Ninja, presets `msvc-*` (Windows) and `gcc-*` (Linux/Docker/CI) |
| C++ deps | GoogleTest 1.15.2 via FetchContent; pybind11 from the Python build environment; Vallado SGP4 vendored (Phase 2) |
| Python | uv workspace (root `pyproject.toml`, one `.venv`, one `uv.lock`); scikit-build-core builds the extension; FastAPI, pydantic v2, pydantic-settings, structlog; pytest, ruff, mypy `--strict` |
| Validation oracles (tests only) | `sgp4` (Rhodes' port of Vallado), `skyfield` |
| Frontend | Vite 8, React 19, TypeScript 7, oxlint, Vitest + Testing Library; CesiumJS with offline NaturalEarthII imagery (Phase 4) |
| CI | GitHub Actions: C++ on MSVC and GCC (Debug + Release), Python on Windows and Linux, frontend on Linux; container build + smoke test |
| Deployment | Docker images (`docker/`): Python 3.12 slim + compiled engine, nginx-unprivileged console and proxy; `compose.yaml` with one ingestion worker (Phase 6, `docs/operations.md`, ADR 0006) |

Departures from the original plan, made during Phase 1:
- **oxlint instead of ESLint.** create-vite 9 ships it as the default. It is much faster and
  covers the rules we need.
- **httpx2 for the FastAPI TestClient.** Starlette 1.10 deprecates httpx for its test client.
- **pybind11 comes from the build environment, not FetchContent.** That keeps the binding
  dependency pinned in one place (`engine/pyproject.toml`).
- **SQLAlchemy is deferred to Phase 3,** when storage actually needs it.

See `docs/adr/` for the reasoning behind each major decision, and `docs/math/` for the
mathematics and its validation (`docs/math/sgp4-verification.md`).
