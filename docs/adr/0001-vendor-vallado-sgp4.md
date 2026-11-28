# ADR 0001 — Vendor Vallado's reference SGP4 rather than reimplementing it

**Status:** Accepted

## Context
SGP4 is a specific analytical theory. GP elements are only meaningful when they are propagated
with the same theory, and the same constants, that were used to fit them. Small departures
(different constants, an old deep-space resonance fix, the wrong treatment of the epoch time)
give results that look plausible but are wrong.

## Decision
Vendor the C++ SGP4 reference code from Vallado, Crawford, Hujsak & Kelso, *Revisiting
Spacetrack Report #3* (AIAA 2006-6753), as distributed by CelesTrak. The code goes in
`engine/third_party/vallado_sgp4/` with a `PROVENANCE.md` recording the source URL, the
version/date, a checksum and the license terms. Our own `Propagator` API wraps it, so its
C-style interface (`elsetrec`, global-style option flags) never leaks into the rest of the
engine.

## Consequences
- The engine is validated against the official verification set: `SGP4-VER.TLE` with the
  archive's `.e` ephemerides (AFSPC mode) and python-sgp4's `tcppver.out` (improved mode).
  It agrees to the printed precision (≤ 5×10⁻⁹ km). See `docs/math/sgp4-verification.md`.
- The distributor states the code carries no license and asks for citation. The terms are
  quoted verbatim in `engine/third_party/vallado_sgp4/LICENSE.txt`.
- Upstream fixes can be merged by diffing the vendored files.
- We still own, and test, everything around the theory: parsing, time handling and frames.
