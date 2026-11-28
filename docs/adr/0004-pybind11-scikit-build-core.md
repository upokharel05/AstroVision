# ADR 0004 — pybind11 + scikit-build-core + uv for the C++/Python boundary

**Status:** Accepted

## Decision
- The bindings use **pybind11**. We considered nanobind (smaller binaries, faster calls) but
  chose pybind11 for maturity, documentation and numpy integration. Our batch-oriented API
  makes per-call overhead irrelevant.
- **scikit-build-core** builds the extension from `engine/pyproject.toml` using the same
  CMake project as the C++ tests, so there is one build definition.
- **uv** manages the Python environment and pins dependencies. The backend consumes the
  engine through a path source, installed in editable mode.
- On Windows the extension is built with **MSVC** so it is ABI-compatible with the
  python.org CPython build. MinGW was rejected for the bindings for that reason.

## Consequences
`uv sync` in `backend/` gives a working environment with the compiled engine.
Contributors on Windows need the VS 2022 Build Tools (C++ workload).
