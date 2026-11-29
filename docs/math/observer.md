# Observer analysis: Sun, Earth shadow, passes and visibility (Phase 5)

Code: `engine/include/astrovision/{sun,passes}.hpp`, `PropagatorBatch::sky_at`
(`batch.hpp`). Backend: `GET /satellites/{id}/passes`, `GET /sky`.

## 1. Sun position

Vallado, *Fundamentals of Astrodynamics and Applications*, Algorithm 29. With T in Julian
centuries since J2000.0:

```
λ_M = 280.460° + 36000.771° T                          mean longitude
M   = 357.5291092° + 35999.05034° T                    mean anomaly
λ   = λ_M + 1.914666471° sin M + 0.019994643° sin 2M   ecliptic longitude
r   = 1.000140612 − 0.016708617 cos M − 0.000139589 cos 2M   [AU]
ε   = 23.439291° − 0.0130042° T                        obliquity
r⊙  = r (cos λ, cos ε sin λ, sin ε sin λ)              mean equator and equinox of date
```

The result is used as a TEME vector and rotated to ITRF with the same per-instant transform
as the satellites. Two approximations, both inside the 0.01° budget:

- **UT1 instead of TDB for T.** |TDB − UT1| ≈ 69 s moves the Sun by ≈ 0.0008°.
- **Mean of date instead of TEME.** These differ by nutation and the equation of the
  equinoxes, ≤ ~20″ ≈ 0.006°.

**Measured against JPL DE421** (75 instants, 2000–2050; Skyfield apparent position):

| | Worst | Bound in test |
|---|---|---|
| Direction | 0.0094° | 0.01° |
| Distance | 8.4e-5 relative | 1.5e-4 |

The distance error comes from terms the series leaves out: the Earth's motion about the
Earth–Moon barycentre (4 670 km, 3.1e-5) and planetary perturbations. Distance doesn't affect
the shadow test; only direction does.

## 2. Earth shadow (illumination)

A satellite is **sunlit** when the segment from it to the Sun's centre misses a spherical
Earth of radius R = 6378.137 km: the closest point of `r + s(r⊙ − r)`, s ∈ [0, 1], must be
at least R from the geocentre. This is the Sun-centre criterion, the same one Skyfield uses.

**Approximations:**
- **Finite solar disc.** The Sun spans 0.53°, so a LEO satellite crosses the penumbra in
  about 8 s. The binary flag marks the half-shadow instant, so physical reality differs by
  at most a few seconds around each transition.
- **Spherical Earth, no atmosphere.** Flattening and atmospheric refraction shift the
  boundary by a few seconds in LEO.

**Measured:** all 31 ISS shadow transitions in 24 h fall inside Skyfield's 1 s sampling
interval.

## 3. Pass prediction

A pass is an interval where the geometric elevation exceeds `min_elevation`. Define
f(t) = elevation(t) − min_elevation, evaluated with checked SGP4 (decay is permanent) →
ITRF → topocentric.

1. **Grid.** Sample f with step h = clamp(P/100, 10 s, 60 s), where P is the mean period.
   That is 56 s for the ISS and 60 s for GEO.
2. **Every local maximum of the samples is refined** with golden-section search to 10 ms.
   A sign-change scan would miss a pass shorter than h, because the pass has no positive
   sample. A maximum near the threshold still shows up as a local maximum of the samples.
   `GrazingPassShorterThanTheGridStepIsFound` builds such a pass (max 0.001° above the
   threshold, a few seconds long) and finds it.
3. **Rise and set.** Around each refined maximum with f > 0, they are bracketed by the
   nearest non-positive grid samples and bisected to 1 ms. Two maxima sharing one rise are
   merged into one pass, keeping the higher culmination.
4. **Window edges.** A pass already up at the window start, or still up at its end, is
   clipped and flagged `starts_before_window` / `ends_after_window`. A geostationary
   satellite in view is one pass flagged at both ends.
5. **SGP4 failure.** The search stops at the first failing sample (e.g. decay) and reports
   the status and time. A pass in progress is clipped there.

Elevation is geometric. Refraction (~0.57° at the horizon) would make rises earlier and
sets later by up to a few seconds for LEO; the API states this in every response.

**Measured against Skyfield `find_events`** (ISS, 3 days, Boulder, Cape Town, Tromsø and
Singapore, minimum elevation 0° and 10°, 312 events):
- Identical event sequences: no missed or extra passes.
- Rise/set within 0.27 s (bound 0.5 s, Skyfield's own resolution).
- Culmination elevation within 1.5e-4° (bound 1e-3°).

The engine test uses Skyfield's frame conventions (GMST82, its DUT1).

The API applies no DUT1. The backend test against the same reference shows the effect:
0.086 s of Earth rotation, ≈ 30 m at Boulder, is ≈ 0.002–0.004° at a 454 km culmination
range. It is part of the Earth-orientation error that every response states.

## 4. Optical visibility

"Visible" means the satellite is sunlit and the Sun's elevation at the observer is below
`twilight` (default −6°, the end of civil twilight; −12° and −18° are selectable). Within
each pass this is sampled every 10 s from the rise; `visible_from` / `visible_until` are the
first and last sampled visible instants, so they are accurate to 10 s.

This is a necessary condition, not a brightness prediction. Visual magnitude (size, attitude,
phase angle) is not modelled, so a "visible" faint object may still be invisible to the eye.

## 5. Whole-catalogue sky (`/sky`)

`PropagatorBatch::sky_at` computes, in one engine call:
- the Sun once for the instant;
- then for every satellite: checked SGP4 → ITRF → look angles and the shadow test.

On the live catalogue (17 055 objects) the request takes 0.25 s warm, including
serialisation. Satellites above `min_elevation` are returned highest first. `not_placed`
counts the objects SGP4 cannot place.
