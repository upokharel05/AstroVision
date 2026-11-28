# ADR 0002 — WGS-72 inside SGP4, WGS-84 for geodesy; TEME→PEF via GMST (IAU-82)

**Status:** Accepted

## Decision
- SGP4 uses the WGS-72 gravity constants, because that is how GP elements are fitted.
- Every geodetic conversion (observer sites, sub-satellite points, altitude) uses the WGS-84
  ellipsoid.
- TEME→PEF is a rotation by GMST (IAU-82), as recommended for SGP4 output in Vallado et al.
  2006. Polar motion is treated as identity (≲ 15 m error) and UT1 is taken as UTC
  (≲ 420 m east-west error at the equator) until IERS EOP data is integrated.

## Consequences
The error budget is documented in `docs/architecture.md` §3. It is small compared with SGP4's
own error (≈ 1 km at epoch, growing with time), but it is stated openly rather than hidden.
