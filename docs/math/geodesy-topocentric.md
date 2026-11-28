# Geodetic coordinates and observer look angles

Implementation: `engine/include/astrovision/geodesy.hpp`, `topocentric.hpp`.
This is the last coordinate step before pass prediction:

```
TEME ──(frames.md)──► ITRF ──► WGS-84 geodetic (φ, λ, h)    sub-satellite point, ground track
                         └──► observer ENU ──► az, el, range, range-rate
```

## 1. WGS-84 geodetic coordinates

The Earth is modelled as an ellipsoid with a = 6378.137 km and f = 1/298.257223563, so
b = a(1 − f) = 6356.752314245 km and e² = f(2 − f). **Geodetic latitude φ** is measured
along the *ellipsoid normal*. It is not the direction to the Earth's centre, which gives
geocentric latitude, and the two differ by up to **0.1924° (≈ 21 km) at 45°**. Heights are
above the ellipsoid, not above mean sea level: the geoid differs from the ellipsoid by
up to about ±100 m.

**Forward (closed form).** With the prime-vertical radius `N(φ) = a/√(1 − e² sin²φ)`:

```
x = (N + h) cos φ cos λ,    y = (N + h) cos φ sin λ,    z = (N(1 − e²) + h) sin φ
```

**Inverse (Bowring 1976).** Write p = √(x² + y²) and let β be the reduced latitude,
tan β = (1 − f) tan φ. The normal to the ellipsoid at the surface point (a cos β, b sin β)
passes through the evolute point (e² a cos³β, −e'² b sin³β). So *every* point on that normal,
at any height, satisfies exactly

```
tan φ = (z + e'² b sin³β) / (p − e² a cos³β)
```

Iterating φ → β → φ converges to the exact geodetic latitude. Two iterations already give
sub-millimetre accuracy, and the engine iterates to machine precision (|Δβ| ≤ 10⁻¹⁵). The
height uses

```
h = p cos φ + (z + e² N sin φ) sin φ − N
```

which is algebraically equal to the textbook forms p/cos φ − N and z/sin φ − N(1 − e²) but
numerically stable at *every* latitude. The first textbook form loses precision near the
poles and the second near the equator. On the polar axis (p = 0) longitude is undefined and
reported as 0.

### Validation
| Check | Result |
|---|---|
| Round trip ECEF → geodetic → ECEF, φ ∈ [−90°, 90°] (incl. 10⁻⁹° from the poles and the equator), λ every 7.5°, h from −10 to 100 000 km | ≤ **4.3×10⁻¹⁶ relative** (2 ulps). The forward map is closed form, so this *proves* the inverse exact |
| Geodetic − geocentric latitude | peaks at 45° with **0.19242°** = 45° − atan(1 − e²) |
| 1 km along the normal | raises h by 1 km to 10⁻¹² km, φ unchanged to 10⁻¹⁵ rad |
| Skyfield, 300 random points from the surface to GEO | Skyfield stops its fixed-point iteration after 3 steps. Derived residual (0.0067)³ × 3.4×10⁻³ ≈ **1.0×10⁻⁹ rad**; measured 4.5×10⁻¹⁰ rad |
| Skyfield's formula iterated to convergence | **7.8×10⁻¹⁶ rad** |
| Skyfield forward map | ≤ 10⁻¹¹ km |

Two effects in the Skyfield comparison are accounted for rather than absorbed into a
tolerance. First, building a Skyfield position from ITRS vectors round-trips through GCRS
with about 6×10⁻¹⁵ relative error, which moves longitude by δ/p; the test measures δ for
each point. Second, Skyfield's height is derived from its truncated latitude with
first-order sensitivity (N + h)·tan φ, and the test checks that this explains the height
difference in every case.

## 2. Topocentric look angles

The observer's local frame is East-North-Up at the **geodetic** latitude, because "up" is
the ellipsoid normal (a plumb line, to within deflection of the vertical, ~10″). With
ρ = r_sat − r_obs in ITRF:

```
ê = (−sin λ, cos λ, 0)
n̂ = (−sin φ cos λ, −sin φ sin λ, cos φ)
û = (cos φ cos λ, cos φ sin λ, sin φ)

azimuth   = atan2(ρ·ê, ρ·n̂)                   from north through east, [0, 2π)
elevation = atan2(ρ·û, √((ρ·ê)² + (ρ·n̂)²))
range     = |ρ|
range-rate = ρ · v_sat / |ρ|                  (the observer is at rest in ITRF)
```

`atan2` keeps both angles well conditioned everywhere. `asin(ρ·û/|ρ|)` loses precision near
the zenith. At the zenith itself azimuth is undefined and reported as 0.

**Elevation is geometric.** Atmospheric refraction lifts apparent elevation by about 0.57°
at the horizon (34′) and by less than 0.01° above 45°. Refraction depends on temperature and
pressure, so it is left to an explicit option for later, because visibility thresholds near
the horizon depend on it.

### Validation
| Check | Result |
|---|---|
| ENU basis | orthonormal and right-handed (ê × n̂ = û). The angle between û and the radial direction equals geodetic − geocentric latitude (0.189° at Boulder) |
| A point on the normal at height h | elevation 90°, range = h − h_obs |
| Cardinal directions | N/E/S/W give azimuth 0/90/180/270° at elevation 0 |
| Geometric horizon on the equator | a 500 km satellite at central angle acos(R/(R + h)) has elevation 0 and range √((R + h)² − R²) |
| Range-rate | equals the line-of-sight velocity component; transverse motion contributes nothing |
| **ISS from 4 sites over 12 h, every 30 s while above −10°** (TLE → SGP4 → TEME → ITRF → look angles) vs Skyfield (`(sat − site).at(t).altaz()`, `frame_latlon_and_rates`) | elevation ≤ **1.1×10⁻¹³ rad**, azimuth·cos(el) ≤ **1.8×10⁻¹³ rad**, range ≤ **1.1×10⁻¹⁰ km**, range-rate ≤ **9.3×10⁻⁹ km/s** |

The range-rate residual is the Earth-rotation-rate convention difference (sidereal vs
inertial, ≤ 10⁻¹¹ rad/s × |r_sat|; see `frames.md`) projected onto the line of sight.

## 3. What these numbers mean, and what they don't

They show that the coordinate mathematics is exact to round-off. They say nothing about
where the satellite *really* is. That is limited by SGP4 and the age of its elements:
about 1 km at epoch, growing by roughly 1–3 km/day in LEO. A 1 km position error seen from
1000 km is 0.06° in pointing. Results shown to users carry the element epoch and age for
exactly this reason.
