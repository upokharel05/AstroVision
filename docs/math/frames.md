# TEME → Earth-fixed (ITRF) transformation

Implementation: `engine/include/astrovision/frames.hpp`, `engine/src/frames.cpp`.
Reference: Vallado, Crawford, Hujsak & Kelso, *Revisiting Spacetrack Report #3*,
AIAA 2006-6753, **Rev 3, Appendix C** (p. 32), and Vallado's `teme2ecef`/`ecef2teme`.

## 1. The chain

SGP4 produces states in **TEME** (True Equator, Mean Equinox). It's a quasi-inertial frame
with no official definition outside SGP4 itself. To get latitude, longitude, ground tracks
or look angles we need the Earth-fixed **ITRF**. Going through the pseudo-Earth-fixed
frame **PEF**:

```
r_PEF  = ROT3(θ) · r_TEME                       θ = θ_GMST82(UT1) [+ Eq_kin]
v_PEF  = ROT3(θ) · v_TEME − ω⊕ × r_PEF          ω⊕ = 7.29211514670698e-5 · (1 − LOD/86400) ẑ  rad/s
r_ITRF = Wᵀ · r_PEF,   v_ITRF = Wᵀ · v_PEF      W = ROT1(y_p) · ROT2(x_p),  r_PEF = W · r_ITRF
```

`ROTn` are **passive** rotations: they rotate the frame, not the vector. So
`ROT3(θ) = [[cos θ, sin θ, 0], [−sin θ, cos θ, 0], [0, 0, 1]]`.

- **θ (Earth rotation angle)** is Greenwich Mean Sidereal Time, IAU-1982 (Vallado eq. 3-45),
  evaluated on **UT1**, not UTC. UT1 = UTC + DUT1, with |DUT1| < 0.9 s.
- **Transport theorem.** Viewed from a rotating frame, a vector at rest in inertial space
  moves at −ω × r. So the velocity loses ω⊕ × r_PEF, about 0.465 km/s at the equator's
  surface, which is ≈ 6% of LEO orbital speed. Leaving it out is a classic error.
- **Polar motion** W: the rotation axis wanders relative to the crust by about 0.5″, which
  is up to 15 m at the surface.
- **LOD** (excess length of day, about 1 ms) scales ω⊕ by about 1×10⁻⁸ relative.

## 2. Two TEME equinox conventions

Rev 3 of the paper (eq. C-1) splits the 1982 equation of the equinoxes into geometric and
kinematic parts, and places the TEME ("uniform") equinox *between* PEF and true-of-date.
TEME→PEF then includes the **kinematic terms**:

```
Eq_kin = 0.00264″ sin Ω☾ + 0.000063″ sin 2Ω☾        (applied after 1997, JD 2450449.5)
Ω☾ = 125.04452222° + (−6962890.5390 T + 7.455 T² + 0.008 T³)″      (IAU 1980)
```

Rev 2 of the paper, python-sgp4 and Skyfield use θ = GMST82 alone. AstroVision supports
both conventions (`TemeEquinox::gmst82_kinematic`, the default, and `TemeEquinox::gmst82`).
They differ by at most 0.0027″: about **8 cm in LEO and 55 cm at GEO**. That's tiny compared
with SGP4's ~1 km error, but it's a definitional difference, so it is explicit, selectable
and tested.

**How this was established.** The paper's example vectors changed between Rev 2 and Rev 3.
The change is a pure z-rotation of 0.00186″, and Eq_kin on that date (Ω☾ ≈ 42.6°) is
0.00185″. The test `RevisionDifferenceIsTheKinematicEquinoxTerm` asserts that they agree
to within 10⁻⁵″.

## 3. Numerical precision: GMST

The IAU-82 polynomial in seconds contains `876600·3600·T`, which is ~1.3×10⁹ s for T ≈ 0.4.
Its double-precision ulp (2.4×10⁻⁷ s) is **1.7×10⁻¹¹ rad**. But `876600 h/century × T`
equals `86400 s × D` (D = days since J2000), which is whole days plus 86400·frac(D). Whole
days vanish modulo a sidereal revolution of 86400 s. With the split Julian date,
`frac(D) = frac(½ + fraction)` exactly, so the engine computes

```
θ[s] = 67310.54841 + 86400·frac(½ + fraction) + 8640184.812866·T + 0.093104·T² − 6.2e-6·T³
```

**Measured: ≤ 3.3×10⁻¹³ rad from exact rational arithmetic over 1950–2100**, about 50×
better than the direct form.

## 4. Validation

### Published examples (`engine/tests/test_frames.cpp`)
Epoch 2004-04-06 07:51:28.386 UTC, DUT1 = −0.439961 s, x_p = −0.140682″, y_p = 0.333309″,
LOD = 0.0015563 s.

| Test | Direction | Convention | max position Δ | max velocity Δ |
|---|---|---|---|---|
| Rev 3, Appendix C | ITRF → TEME | GMST82 + Eq_kin | 4.9×10⁻⁸ km | 4.8×10⁻¹⁰ km/s |
| Rev 2, Appendix C (via Skyfield's transcription) | TEME → ITRF | GMST82 | 4.9–5.1×10⁻⁸ km | 6.3×10⁻¹⁰ km/s |

Two properties of the published numbers have to be accounted for:

1. **Printed precision.** Every published position ends in a padding zero
   (`−1033.479 383 00`), so positions are given to 7 decimals (10⁻⁷ km) and velocities to
   9. When converting a rounded input to a rounded output, each output component mixes two
   input components, giving `|Δ| ≤ (√2 + 1)·u/2`: **1.21×10⁻⁷ km and 1.21×10⁻⁹ km/s**.
   This also explains the 5×10⁻⁸ km tolerance in Skyfield's version of this test.
2. **The reference's time quantisation.** The paper's numbers were computed with UT1 as a
   single double JD (spacing 40 µs). Evaluating `2453101.5 + 28288.386/86400 − 0.439961/86400`
   in double shifts the instant by **+22.8 µs**, which is 1.32×10⁻⁵ km of Earth rotation at
   this radius. AstroVision carries time exactly, so the test feeds the same quantised
   instant to reproduce the digits. `DiscrepancyAtExactInstantIsTheQuantisationRotation`
   then shows that at the exact instant the whole difference equals the predicted rotation
   ω·22.8 µs. Skyfield's own `TEME_to_ITRF` behaves the same way: with the single-double JD
   it is 4.9×10⁻⁸ km from the paper, and with the exact split JD it is 1.32×10⁻⁵ km, as ours is.

### Independent implementation: Skyfield (`engine/tests/python/test_frames_skyfield.py`)
Skyfield implements the Rev 2 convention with two deliberate differences, both predicted
rather than absorbed into tolerances:

| Difference | Prediction | Measured |
|---|---|---|
| Velocity term uses dθ/dt (sidereal rate, 7.2921158553×10⁻⁵ rad/s) instead of the inertial ω⊕ | `Δv = −(θ̇ − ω⊕) ẑ × r_PEF`; θ̇ − ω⊕ ≈ 7.1×10⁻¹² rad/s is the general precession in RA | raw Δv up to 2.7×10⁻⁷ km/s; **after subtracting the prediction: 5×10⁻¹³ km/s** |
| Polar-motion matrix order (rot_x·rot_y vs ROT2ᵀ·ROT1ᵀ) | z-rotation ≈ x_p·y_p, so |Δr| ≲ \|x_p y_p\|·\|r\| | within bound (100 random cases) |
| GMST evaluation noise | Skyfield ≈ 2.9×10⁻¹² rad, ours 3.3×10⁻¹³ rad | max \|Δr\|/\|r\| = 7.7×10⁻¹⁴ (200 random cases, LEO–GEO, 2000–2040) |

**Why the inertial rate is correct for SGP4 output.** TEME of date slowly precesses relative
to inertial space, but SGP4's velocity is computed as if the frame were inertial. The
apparent rotation rate between the SGP4 velocity and the Earth-fixed frame is therefore the
Earth's inertial rate ω⊕ = θ̇_sidereal − precession rate. Vallado's choice is correct here.
The practical effect (≈ 5 cm/s in LEO) is below SGP4's own velocity error, but it's no
longer unexplained.

**End to end** (ISS TLE → SGP4 → TEME → ITRF, ±1 day around epoch) against Skyfield plus
python-sgp4, with DUT1 from Skyfield's IERS data: **|Δr| ≤ 1.4×10⁻¹⁰ km (0.1 µm)**.

### Physical checks
- A point fixed on the Earth moves in TEME at ω⊕ × r (0.4651 km/s at the equator).
- An inertially fixed point drifts westward in ITRF.
- A UT1 offset of Δt rotates ITRF positions by −θ̇·Δt about z.
- The polar-motion matrix is orthonormal; 0.5″ moves a polar point by 15.5 m.
- Round trips TEME → ITRF → TEME are exact to 10⁻¹¹ km and 10⁻¹⁴ km/s.
- Implausible EOP values (arcseconds passed as radians, TAI−UTC passed as DUT1) are rejected.

## 5. Error budget without EOP data

| Omission | Effect |
|---|---|
| DUT1 = 0 (UT1 ≈ UTC) | up to 0.9 s × 465 m/s ≈ **420 m** east-west at the equator |
| x_p = y_p = 0 | ≲ **15 m** |
| LOD = 0 | ≲ 10⁻⁵ m/s in velocity |
| Equinox convention | ≤ 8 cm (LEO), 55 cm (GEO) |

All are below SGP4's own error (~1 km at epoch, growing by 1–3 km/day in LEO), but DUT1
clearly dominates. Supplying IERS DUT1 from the backend is planned for Phase 3.
