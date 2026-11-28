"""Geodetic coordinates and look angles cross-checked against Skyfield.

Geodesy. Skyfield inverts ITRF → geodetic with the fixed-point iteration
φ ← atan2(z + N e² sin φ, p), stopped after exactly three iterations. Each iteration shrinks
the error by about e²·N/(N + h) ≤ 0.0067, starting from the geocentric latitude, which is
off by ≤ 3.4e-3 rad. Its residual is therefore ≤ 0.0067³ · 3.4e-3 ≈ 1.0e-9 rad (about 6 mm
on the ground). Ours iterates to machine precision (proved exact by the C++ round-trip test).
So we assert agreement within that derived truncation bound, and show it disappears when
Skyfield's own formula is iterated to convergence.

Look angles. Skyfield computes topocentric positions through GCRS with IAU 2000
precession-nutation. That is mathematically equivalent to our TEME → ITRF path, because
its TEME frame is defined so the two cancel exactly. Expected differences:
  * angles: satellite-position agreement ~1e-10 km (test_frames_skyfield) over ranges
    ≥ 400 km gives < 1e-12 rad, plus matrix round-off; we allow 1e-9 rad (0.2 mas);
  * range: < 1e-8 km;
  * range-rate: the two codes use Earth-rotation rates that differ by ≤ 1e-11 rad/s
    (sidereal vs inertial, see test_frames_skyfield), which changes the velocity by
    ≤ 1e-11 · |r_sat| ≈ 7e-8 km/s; we allow 1e-7 km/s.
"""

from __future__ import annotations

import math
import random
from datetime import timedelta

import astrovision_engine as av
import numpy as np
import pytest
from skyfield.api import EarthSatellite, load, wgs84
from skyfield.framelib import itrs
from skyfield.positionlib import Geocentric
from skyfield.units import Distance, Velocity

ISS_LINE1 = "1 25544U 98067A   08264.51782528 -.00002182  00000-0 -11606-4 0  2927"
ISS_LINE2 = "2 25544  51.6416 247.4627 0006703 130.5360 325.0288 15.72125391563537"

E2 = 6.69437999014e-3
SKYFIELD_TRUNCATION_RAD = 0.0067**3 * 3.4e-3  # ≈ 1.0e-9 rad, see module docstring

TS = load.timescale(builtin=True)
T0 = TS.utc(2026, 11, 28, 12)


def skyfield_geodetic(
    r_itrf_km: tuple[float, float, float],
) -> tuple[float, float, float, float]:
    """Skyfield's geodetic coordinates of an ITRS position, plus the harness error.

    Building a Skyfield position from ITRS vectors goes ITRS → GCRS internally, and
    geographic_position_of() goes back. That round trip is not exact (its precession-nutation
    matrices are orthonormal only to ~1e-15), so we also return how far the position Skyfield
    actually used is from ours [km].
    """
    position = Geocentric.from_time_and_frame_vectors(
        T0, itrs, Distance(km=np.array(r_itrf_km)), Velocity(km_per_s=np.zeros(3))
    )
    harness_error_km = float(np.linalg.norm(position.frame_xyz(itrs).km - np.array(r_itrf_km)))
    g = wgs84.geographic_position_of(position)
    return (
        float(g.latitude.radians),
        float(g.longitude.radians),
        float(g.elevation.km),
        harness_error_km,
    )


def converged_fixed_point_latitude(r: tuple[float, float, float]) -> float:
    """Skyfield's latitude iteration, run to convergence instead of three steps."""
    x, y, z = r
    p = math.hypot(x, y)
    lat = math.atan2(z, p)
    for _ in range(50):
        sin_lat = math.sin(lat)
        n = 6378.137 / math.sqrt(1.0 - E2 * sin_lat * sin_lat)
        lat = math.atan2(z + n * E2 * sin_lat, p)
    return lat


def random_points(n: int, seed: int) -> list[tuple[float, float, float]]:
    rng = random.Random(seed)
    points = []
    for _ in range(n):
        g = av.Geodetic.from_degrees(
            math.degrees(math.asin(rng.uniform(-1, 1))),  # uniform on the sphere
            rng.uniform(-180, 180),
            rng.choice([rng.uniform(-0.4, 9.0), rng.uniform(150, 2000), rng.uniform(19000, 42000)]),
        )
        points.append(av.geodetic_to_itrf(g))
    return points


@pytest.mark.parametrize("r", random_points(300, seed=84))
def test_geodetic_matches_skyfield_within_its_truncation(r: tuple[float, float, float]) -> None:
    ours = av.itrf_to_geodetic(r)
    lat, lon, h, harness_km = skyfield_geodetic(r)
    p = math.hypot(r[0], r[1])

    d_lat = abs(ours.latitude_rad - lat)
    assert d_lat <= SKYFIELD_TRUNCATION_RAD

    # Longitude is exact in both codes; only the harness's position error δ remains, which
    # moves the longitude by δ/p.
    assert abs(math.remainder(ours.longitude_rad - lon, 2 * math.pi)) <= 2 * harness_km / p + 1e-15

    # Skyfield derives h from its (truncated) latitude with first-order sensitivity
    # ∂h/∂φ ≈ (N + h)·tan φ. So the h difference must be explained by this case's measured
    # latitude difference (50% margin for the ∂N/∂φ term), plus the harness error.
    n_plus_h = 6378.137 + abs(ours.height_km)
    explained = 1.5 * n_plus_h * abs(math.tan(ours.latitude_rad)) * d_lat
    assert abs(ours.height_km - h) <= explained + 2 * harness_km + 1e-12


@pytest.mark.parametrize("r", random_points(300, seed=1984))
def test_converged_fixed_point_agrees_to_round_off(r: tuple[float, float, float]) -> None:
    """With Skyfield's iteration run to convergence the truncation disappears."""
    assert abs(av.itrf_to_geodetic(r).latitude_rad - converged_fixed_point_latitude(r)) <= 2e-15


def test_forward_map_matches_skyfield() -> None:
    rng = random.Random(7)
    for _ in range(200):
        lat = rng.uniform(-90, 90)
        lon = rng.uniform(-180, 180)
        h_km = rng.uniform(-0.4, 9.0)
        ours = np.array(av.geodetic_to_itrf(av.Geodetic.from_degrees(lat, lon, h_km)))
        theirs = wgs84.latlon(lat, lon, elevation_m=h_km * 1000.0).itrs_xyz.km
        assert np.abs(ours - theirs).max() <= 1e-11


def iss_passes_from(site_lat: float, site_lon: float, site_h_km: float):  # type: ignore[no-untyped-def]
    """Yield (ours LookAngles, skyfield alt, az, range, range_rate) every 30 s for 12 h."""
    sat = EarthSatellite(ISS_LINE1, ISS_LINE2, "ISS (ZARYA)", TS)
    prop = av.Sgp4Propagator(av.parse_tle(ISS_LINE1, ISS_LINE2))
    observer = av.Observer(av.Geodetic.from_degrees(site_lat, site_lon, site_h_km))
    site = wgs84.latlon(site_lat, site_lon, elevation_m=site_h_km * 1000.0)
    epoch = av.julian_date_to_datetime(prop.elements.epoch)
    for k in range(0, 12 * 120):
        when = epoch + timedelta(seconds=30 * k)
        t = TS.from_datetime(when)
        sample = av.propagate(prop, when)
        r, v = av.teme_to_itrf(
            sample.position_teme_km,
            sample.velocity_teme_km_s,
            when,
            av.EarthOrientation(ut1_minus_utc_s=float(t.dut1)),
            av.TemeEquinox.GMST82,  # Skyfield's TEME convention
        )
        ours = av.look_angles(observer, r, v)
        if ours.elevation_rad < math.radians(-10.0):
            continue  # far below the horizon: irrelevant for observation
        topocentric = (sat - site).at(t)
        alt, az, dist = topocentric.altaz()
        range_rate = topocentric.frame_latlon_and_rates(site)[5].km_per_s
        yield ours, alt.radians, az.radians, dist.km, float(range_rate)


@pytest.mark.parametrize(
    ("lat", "lon", "h_km"),
    [(40.015, -105.27, 1.655), (-33.9, 18.4, 0.0), (64.84, -147.72, 0.14), (0.0, 0.0, 0.0)],
    ids=["boulder", "cape-town", "fairbanks", "null-island"],
)
def test_iss_look_angles_match_skyfield(lat: float, lon: float, h_km: float) -> None:
    rows = list(iss_passes_from(lat, lon, h_km))
    assert len(rows) > 10, "expected the ISS to come within 10° of the horizon"
    worst = {"el": 0.0, "az": 0.0, "range": 0.0, "rate": 0.0}
    for ours, alt, az, dist, rate in rows:
        worst["el"] = max(worst["el"], abs(ours.elevation_rad - alt))
        if ours.elevation_rad < math.radians(89.0):  # azimuth is ill-conditioned at zenith
            d_az = abs(math.remainder(ours.azimuth_rad - az, 2 * math.pi))
            worst["az"] = max(worst["az"], d_az * math.cos(ours.elevation_rad))
        worst["range"] = max(worst["range"], abs(ours.range_km - dist))
        worst["rate"] = max(worst["rate"], abs(ours.range_rate_km_s - rate))
    assert worst["el"] <= 1e-9
    assert worst["az"] <= 1e-9
    assert worst["range"] <= 1e-8
    assert worst["rate"] <= 1e-7
