# SGP4 in AstroVision: theory, integration and verification

AstroVision propagates public GP orbital elements with the reference SGP4 implementation of
Vallado, Crawford, Hujsak & Kelso, *Revisiting Spacetrack Report #3*, AIAA 2006-6753 (2006),
<https://celestrak.org/publications/AIAA/2006-6753/>. The code is vendored unmodified in
`engine/third_party/vallado_sgp4/`; see `PROVENANCE.md` and `LICENSE.txt` there.

## 1. What SGP4 computes

SGP4 is an **analytical general-perturbations theory**. It is Brouwer's mean-element theory
with the Lyddane modification, as adapted by Hoots & Roehrich (Spacetrack Report #3, 1980).
It does not integrate forces step by step (except for deep-space resonances, see below).
A GP element set holds **mean** elements: averaged quantities that the producer fitted to
tracking data *using SGP4 itself*. That is why:

- the elements only mean something when propagated with SGP4;
- SGP4 must use the **WGS-72** constants the fit used (μ = 398600.8 km³/s²,
  R = 6378.135 km, J₂ = 1.082616×10⁻³, J₃, J₄);
- applying the two-body formulas to mean elements gives the wrong state.

Propagating to `t` minutes after epoch happens in four stages:

1. **Kozai → Brouwer mean motion** (`initl`). The published *n* is Kozai's. With
   `a₁ = (kₑ/n)^(2/3)` and `δ = ¾·J₂·(3cos²i − 1)/((1−e²)^{3/2}·a²)`, a short fixed-point
   step gives the Brouwer mean motion `n̄ = n/(1 + δ₀)` and semi-major axis `ā`.
2. **Secular terms.** J₂ (with J₂² and J₄ corrections) drives linear drift in M, ω and Ω.
   Drag enters through **B\*** with a power-law density model `((q₀ − s)/(r − s))⁴`. The
   parameter `s` is lowered for perigee below 156 km (and fixed below 98 km), and for perigee
   below 220 km a simplified drag form is used. Drag makes `a` and `e` decay as polynomials in
   *t* (coefficients C₁…C₅, D₂…D₄).
3. **Deep space (period ≥ 225 min; SDP4).** Adds lunar and solar secular and long-period
   terms (`dscom`, `dpper`). For orbits resonant with Earth's tesseral harmonics (12 h
   Molniya/GPS-like and 24 h geosynchronous), the resonance terms are numerically integrated
   with 720-min steps (`dspace`).
4. **Periodics and Kepler's equation.** Long-period (J₃) and short-period (J₂) periodics are
   added, Kepler's equation `E − e sin E = M` is solved by Newton iteration, and the
   orientation vectors give **r** and **v** in **TEME** (True Equator, Mean Equinox).

Output frame: **TEME**. Earth-fixed coordinates come from `frames.hpp`; see `frames.md`.

### Error codes (this release)
| Code | Condition | Meaning |
|---|---|---|
| 1 | mean `e ≥ 1` or `e < −0.001` | no bound orbit |
| 2 | mean motion `n ≤ 0` | drag has driven `n` through zero |
| 3 | perturbed `e ∉ [0, 1]` (deep space) | lunisolar terms push `e` out of range |
| 4 | semi-latus rectum `p < 0` | degenerate geometry |
| 6 | `r < 1 Earth radius` | decayed |

Code 5 is retired in this release. AstroVision reports codes as `Sgp4Status` values rather
than exceptions, because "decayed at this time" is a valid answer. Elements that fail **at
epoch** are rejected with `InvalidElementsError`.

### Operation mode
`'a'` (AFSPC) reproduces the Air Force implementation that generates the elements. For
low-inclination deep-space orbits it wraps the Lyddane-modified node `Ω = atan2(α, β)` into
[0, 2π). Because `Ω` also enters the longitude `x_ls = M + ω + cos i · Ω`, that wrap
produces a discrete km-level jump. `'i'` (improved) avoids it. **AstroVision defaults to
AFSPC**, for compatibility with how the elements were produced.

## 2. Integration

- Production code calls only `sgp4init` and `sgp4`. AstroVision parses TLEs itself
  (`engine/src/tle.cpp`) and converts units **with the same expressions as `twoline2rv`**:

  | Field | Published | `sgp4init` input |
  |---|---|---|
  | i, Ω, ω, M | deg | × π/180 |
  | n | rev/day | ÷ (1440/2π) → rad/min |
  | ṅ/2, n̈/6 | rev/day², rev/day³ | ÷ (1440/2π · 1440), ÷ (1440/2π · 1440²) |
  | epoch | year + day of year | (jd + jdF) − 2433281.5 days since 0 Jan 1950 |
  | B\*, e | as published | unchanged |

  Implied-decimal TLE fields (`" 28098-4"`) are read as `"0.28098"` with a correctly rounded
  conversion and multiplied by `pow(10, −4)`, which is exactly what `twoline2rv`'s `sscanf`
  path does. The test suite shows the results are **bit-identical**.
- **Thread safety.** `sgp4()` mutates its `elsetrec`: the deep-space integrator caches
  `atime`, `xli` and `xni` there. `Sgp4Propagator` keeps the initialised record immutable and
  propagates a private copy (about 1.5 KB) on every call, so it can be shared between
  threads and results don't depend on call order. Batch calls copy once and continue the
  integrator, and the tests show that gives bit-identical results.
- **Floating point.** The vendored code and the core library are compiled with
  `/fp:precise` (MSVC) or `-ffp-contract=off` (GCC). No fast-math, no FMA contraction.

## 3. Verification

### Oracles
| Oracle | Origin | Mode | Coverage |
|---|---|---|---|
| `e/*.e` | official AIAA-2006-6753 archive, 2021 C++ driver | AFSPC (`'a'`) | 32 of 33 cases (the first run of 20413 was overwritten by the second) |
| `tcppver.out` | python-sgp4 2.27 distribution of Vallado's C++ output | improved (`'i'`) | all 33 cases |

**How the modes were established.** Running all cases in both modes, the oracles differ only
for case 23599 (6.9° inclination, deep space): 0.96 km after t = 280.5 min. AFSPC mode
reproduces `.e`, and improved mode reproduces `tcppver.out`, both to the last printed digit.
`OperationModesDifferOnlyThroughTheLyddaneNodeWrap` pins this behaviour down.

### What is checked (`engine/tests/test_sgp4_verification.cpp`)
1. **Parser equivalence.** For every case, our `sgp4init` inputs are bit-identical to
   `twoline2rv`'s (i, Ω, e, ω, M, n, B\*, ṅ, n̈). The epoch agrees within 1 µs: `twoline2rv`
   round-trips the day-of-year through h/m/s, while we add the day fraction directly.
2. **Ephemerides.** The reference driver's time-stepping rules are replayed (t = 0, then
   start…stop in steps, clamped at stop) and each oracle is compared in its own mode.
3. **Error behaviour.** The row count must match, so propagation fails at exactly the
   reference step. Cases 22312 and 28350 (code 1), 28872 and 29141 (code 6), 33333 (code 4)
   and 20413b (code 6 after 1 844 340 min) all stop where the reference stops.
4. **Determinism.** Batch results equal per-call results bit for bit.
5. **Checksums.** Valid for all cases except the three hand-edited ones (33333–33335).

### Tolerances
The oracles print positions to 10⁻⁸ km and velocities to 10⁻⁹ km/s, so the strictest
meaningful check is **per component, within half a unit in the last printed digit**:

- position: 0.5×10⁻⁸ km + 10⁻¹⁰ km slack;
- velocity: 0.5×10⁻⁹ km/s + 10⁻¹¹ km/s slack.

The slack covers **cross-toolchain arithmetic noise**. `sin`, `cos`, `atan2` and `pow` are
not required to be correctly rounded, so different C runtimes differ by ulps. When a true
value sits near a rounding boundary, that noise can flip the last printed digit. Observed:
28057 against `tcppver.out` reached 5.03×10⁻⁹ km, about 30 ulps (≈ 27 nm) beyond the half
unit.

**Long arcs** (|t| > 10⁵ min, only case 20413b at t ≈ 1.84×10⁶ min, 3.5 years) use
2×10⁻⁷ km. At that time the phase arguments are about 2000 rad (ulp ≈ 2×10⁻¹³ rad, i.e.
about 2×10⁻⁸ km at r ≈ 80 000 km), and 2561 resonance-integrator steps accumulate rounding.
The evidence that this is toolchain-dependent rather than algorithmic:

| 20413b, long arc | vs `.e` | vs `tcppver.out` |
|---|---|---|
| the two oracles, against each other | 1.21×10⁻⁷ km ||
| AstroVision, MSVC 19.44 / UCRT | 3.15×10⁻⁸ km | 1.17×10⁻⁷ km |
| AstroVision, GCC 13.3 / glibc | 5.00×10⁻⁹ km | 1.15×10⁻⁷ km |

### Results (2026-11-28)
All 33 cases pass on MSVC 19.44 (Debug and Release) and GCC 13.3 (Debug). Excluding the long
arc, the largest per-component deviation across all cases and both oracles is
**5.03×10⁻⁹ km** (5 µm) in position and **5.00×10⁻¹⁰ km/s** in velocity. That is agreement to
the oracles' printed precision.

### Case 33334: a reference-driver artifact
33334 was meant to exercise error code 2, but SGP4 rejects it at epoch with error 3. The
driver prints a t = 0 row anyway, and because `sgp4()` returns before writing r and v on
error 3, that row is the **previous case's last state** (33333 at t = 20 min), byte for byte.
AstroVision rejects these elements at construction. The test
`EpochFailureCaseIsRejectedAndReferenceRowIsStale` asserts both facts.

### SGP4 failures are not permanent in the raw model, so the engine makes them permanent
Raw SGP4 can report "ok" again *after* a failure. Once the drag polynomials have taken a
high-drag orbit below the surface, they keep evolving and the radius can climb back above
1 ER. MINOTAUR R/B (28872) is decayed from about 54 min, "ok" at 120 min, decayed at 1440 min,
"ok" at 1470 min. The positions in those "ok" windows are meaningless. The reference driver
avoids this by stopping at the first error. `Sgp4Propagator::propagate_checked` applies the
same rule to single evaluations:

- scan from the epoch toward t at period/8 and take any raw SGP4 error;
- if the singly averaged mean perigee radius `am·(1 − em)` (left in the record by `sgp4()`)
  is below 1 ER, evaluate SGP4 **at the next perigee passage** (the |r| minimum, found by
  sampling plus golden-section search). On an eccentric orbit the radius dips below the
  surface only for minutes around perigee, which coarse sampling would miss;
- every failure reported is one raw SGP4 itself reports, so the guard is never stricter
  than SGP4: before the first failure, results are bit-identical to `propagate()`.

Verified against the whole suite (`CheckedPropagationHonoursTheStopRule`): before each
reference stop, checked equals raw bit for bit; at every later driver time it reports
failure. The API and the batch use checked propagation only.

**Finding: case 20413b.** Raw SGP4 reports this SL-12 R/B (e = 0.79) **decayed at
1 505 861 min (2.86 years)**: lunisolar perturbations lower its perigee, initially 16 500 km
up, below the surface. The dip lasts only minutes (the record is "ok" again 30 min later).
The reference driver samples t = 0 and then 1 844 000 min onwards, so it never saw the decay.
Its official rows, which we reproduce to 10⁻⁸ km, are therefore post-decay values. They
remain a valid numerical-reproducibility check but are not physical positions.

## 4. Independent physics validation (`engine/tests/test_sgp4_physics.cpp`)

Matching the reference shows we reproduce Vallado's code. These checks compare SGP4 output
against **first-order J₂ theory**, which shares no code with SGP4, so a units or frame error
common to both would still be caught.

For a drag-free orbit (n = 12 rev/day, e = 0.1, i = 51.6°), osculating Ω and ω are
computed from each TEME state (`h = r × v`, the Laplace–Runge–Lenz vector) and fitted with a
straight line. Short-period terms average out. ω is fitted over one full apsidal cycle so the
J₃ long-period term (∝ cos ω) cancels.

| Rate | Theory | SGP4 (fitted) | Relative difference |
|---|---|---|---|
| `Ω̇ = −(3/2) n̄ J₂ (R/p)² cos i` | −2.7843°/day | −2.7854°/day | +3.9×10⁻⁴ |
| `ω̇ = (3/4) n̄ J₂ (R/p)² (5cos²i − 1)` | +2.0824°/day | +2.0817°/day | −3.3×10⁻⁴ |

The residuals are about the size of the J₂² terms SGP4 adds (J₂/p² ≈ 7×10⁻⁴). A units error
would show up as a factor of 57 or 1440. Further checks:
- at the critical inclination 63.435° apsidal rotation nearly vanishes (< 2% of the 51.6° rate);
- a polar orbit shows no nodal regression;
- positive B\* shrinks the orbit-averaged semi-major axis.

## 5. Related and remaining work
- TEME → ITRF: done; see `frames.md`. The end-to-end chain (TLE → SGP4 → ITRF) agrees with
  Skyfield + python-sgp4 to 0.1 µm.
- Python bindings for parsing, propagation and frames: done.
- ITRF → geodetic and topocentric: done; see `geodesy-topocentric.md`.
- OMM parsing: done; see `omm.md`. Phase 2's engine scope is complete.
