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
| `scripts/` | Developer environment helpers |

## Status
Phase 1 (foundation) is in progress. See `docs/architecture.md`.

## Prerequisites (Windows)
- Visual Studio 2022 Build Tools with the **Desktop development with C++** workload
- [uv](https://docs.astral.sh/uv/) (Python 3.12), then `uv tool install cmake` and `uv tool install ninja`
- Node.js ≥ 20
- Git

Linux builds use gcc ≥ 12 with the `gcc-*` CMake presets.

## Data sources
Orbital elements: [CelesTrak](https://celestrak.org) GP data (OMM JSON). Please respect
CelesTrak's usage policy. AstroVision does not re-fetch a group more often than its ~2 h
update cadence.
