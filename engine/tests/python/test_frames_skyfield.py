"""Cross-check of TEME → ITRF against Skyfield, an independent implementation.

Skyfield implements AIAA 2006-6753 Appendix C (Rev 2 convention: GMST82 without the
kinematic equinox terms) with two deliberate differences from Vallado's teme2ecef, which
AstroVision follows. Both are *predicted* here rather than absorbed into loose tolerances:

1. Velocity transport term. Skyfield uses dθ_GMST/dt (the sidereal rate, about
   7.2921158553e-5 rad/s), while Vallado uses the inertial rate ω⊕ = 7.29211514670698e-5 rad/s.
   The difference, ~7.1e-12 rad/s, is the general precession in right ascension. Hence

       v_skyfield − v_ours = −(θ̇ − ω⊕) ẑ × r_PEF        (≈ 5e-8 km/s in LEO)

   which the test closes to round-off.
2. Polar-motion order: Skyfield applies rot_x(y_p)·rot_y(x_p) to r_PEF, Vallado
   ROT2(−x_p)·ROT1(−y_p). These differ by a z rotation of about x_p·y_p, so
   |Δr| ≲ |x_p y_p| |r|.
"""

from __future__ import annotations

import math
import random
from datetime import UTC, datetime, timedelta

import astrovision_engine as av
import numpy as np
import pytest
from skyfield.api import EarthSatellite, load
from skyfield.constants import AU_KM, DAY_S
from skyfield.sgp4lib import TEME_to_ITRF

ARCSEC = math.pi / (180 * 3600)

# Rotation-angle noise between the two GMST evaluations. Skyfield computes g/DAY_S % 1 with
# g/86400 ≈ 1e4·T revolutions (ulp 4.5e-13 rev = 2.9e-12 rad at T = 0.4); ours is exact to
# ~3.3e-13 rad. Bound: 5e-12 rad.
ANGLE_NOISE_RAD = 5e-12

# ISS (ZARYA) example from CelesTrak's TLE format documentation.
ISS_LINE1 = "1 25544U 98067A   08264.51782528 -.00002182  00000-0 -11606-4 0  2927"
ISS_LINE2 = "2 25544  51.6416 247.4627 0006703 130.5360 325.0288 15.72125391563537"


def gmst82_rate_rad_s(t_centuries: float) -> float:
    """dθ_GMST82/dt [rad/s], differentiated independently from Vallado eq. 3-45."""
    dg_s_per_century = 8640184.812866 + 2 * 0.093104 * t_centuries - 3 * 6.2e-6 * t_centuries**2
    day_s = float(DAY_S)
    sidereal_s_per_solar_s = 1.0 + dg_s_per_century / (day_s * 36525.0)
    return sidereal_s_per_solar_s * 2 * math.pi / day_s


def random_cases(n: int, seed: int) -> list[tuple[np.ndarray, np.ndarray, datetime, float]]:
    """Plausible LEO-to-GEO TEME states at times 2000-2040 with |DUT1| < 0.9 s."""
    rng = random.Random(seed)
    cases = []
    for _ in range(n):
        radius = rng.uniform(6600.0, 42500.0)
        direction = np.array([rng.gauss(0, 1) for _ in range(3)])
        r = radius * direction / np.linalg.norm(direction)
        v = np.array([rng.gauss(0, 1) for _ in range(3)])
        v = math.sqrt(398600.8 / radius) * v / np.linalg.norm(v)
        when = datetime(2000, 1, 1, tzinfo=UTC) + timedelta(
            seconds=rng.uniform(0, 40 * 365.25 * 86400), microseconds=rng.randrange(10**6)
        )
        cases.append((r, v, when, rng.uniform(-0.9, 0.9)))
    return cases


def skyfield_teme_to_itrf(
    r: np.ndarray, v: np.ndarray, when: datetime, dut1: float, xp: float = 0.0, yp: float = 0.0
) -> tuple[np.ndarray, np.ndarray]:
    """Skyfield's TEME_to_ITRF with the *same* split UT1 Julian date that we use."""
    jd = av.to_julian_date(when)
    fraction_ut1 = jd.fraction + dut1 / DAY_S
    r_itrf, v_itrf_per_day = TEME_to_ITRF(jd.whole, r, v * DAY_S, xp, yp, fraction_ut1)
    return np.asarray(r_itrf), np.asarray(v_itrf_per_day) / DAY_S


def ours(
    r: np.ndarray, v: np.ndarray, when: datetime, dut1: float, xp: float = 0.0, yp: float = 0.0
) -> tuple[np.ndarray, np.ndarray]:
    eop = av.EarthOrientation(ut1_minus_utc_s=dut1, polar_motion_x_rad=xp, polar_motion_y_rad=yp)
    r_itrf, v_itrf = av.teme_to_itrf(
        tuple(r),
        tuple(v),
        when,
        eop,
        av.TemeEquinox.GMST82,  # Skyfield's convention
    )
    return np.array(r_itrf), np.array(v_itrf)


@pytest.mark.parametrize("case", random_cases(200, seed=20261128))
def test_position_matches_skyfield_without_polar_motion(
    case: tuple[np.ndarray, np.ndarray, datetime, float],
) -> None:
    r, v, when, dut1 = case
    r_sky, _ = skyfield_teme_to_itrf(r, v, when, dut1)
    r_av, _ = ours(r, v, when, dut1)
    # Same rotation angle up to evaluation noise: ≤ 5e-12 · |r| ≈ 2e-7 km at GEO.
    assert np.abs(r_sky - r_av).max() <= ANGLE_NOISE_RAD * np.linalg.norm(r) + 1e-12


@pytest.mark.parametrize("case", random_cases(200, seed=1957))
def test_velocity_difference_is_exactly_the_precession_rate_term(
    case: tuple[np.ndarray, np.ndarray, datetime, float],
) -> None:
    r, v, when, dut1 = case
    _, v_sky = skyfield_teme_to_itrf(r, v, when, dut1)
    r_av, v_av = ours(r, v, when, dut1)

    jd_ut1 = av.JulianDate(av.to_julian_date(when).whole, av.to_julian_date(when).fraction)
    theta_dot = gmst82_rate_rad_s(av.julian_centuries_since_j2000(jd_ut1))
    omega = av.earth_rotation_rate(0.0)
    predicted = -(theta_dot - omega) * np.cross([0.0, 0.0, 1.0], r_av)

    raw = np.abs(v_sky - v_av).max()
    residual = np.abs((v_sky - v_av) - predicted).max()
    # The raw difference is real and sizeable: (θ̇ − ω⊕) ≈ 7.1e-12 rad/s times |r_xy|...
    assert raw > 1e-12 * np.linalg.norm(r[:2])
    # ...and the prediction removes it down to the angle noise acting on |v|.
    assert residual <= ANGLE_NOISE_RAD * np.linalg.norm(v) + 1e-14


@pytest.mark.parametrize("case", random_cases(100, seed=6753))
def test_position_with_polar_motion_differs_only_by_matrix_order(
    case: tuple[np.ndarray, np.ndarray, datetime, float],
) -> None:
    r, v, when, dut1 = case
    rng = random.Random(hash(when))
    xp = rng.uniform(-0.5, 0.5) * ARCSEC
    yp = rng.uniform(-0.5, 0.5) * ARCSEC
    r_sky, _ = skyfield_teme_to_itrf(r, v, when, dut1, xp, yp)
    r_av, _ = ours(r, v, when, dut1, xp, yp)
    # Non-commuting small rotations: the two orders differ by a z rotation of ~x_p·y_p.
    bound = (abs(xp * yp) + ANGLE_NOISE_RAD) * np.linalg.norm(r) + 1e-12
    assert np.linalg.norm(r_sky - r_av) <= bound


def test_round_trip_through_python_api() -> None:
    when = datetime(2026, 11, 28, 21, 3, 0, 123456, tzinfo=UTC)
    eop = av.EarthOrientation(-0.2, 0.1 * ARCSEC, 0.3 * ARCSEC, 0.0012)
    r0, v0 = (-2104.1, 6420.9, 1932.0), (-6.41, -1.73, 3.98)
    r1, v1 = av.teme_to_itrf(r0, v0, when, eop)
    r2, v2 = av.itrf_to_teme(r1, v1, when, eop)
    assert max(abs(a - b) for a, b in zip(r0, r2, strict=True)) < 1e-11
    assert max(abs(a - b) for a, b in zip(v0, v2, strict=True)) < 1e-14


def test_naive_datetime_rejected_by_frames() -> None:
    with pytest.raises(av.InvalidArgumentError, match="naive"):
        av.teme_to_itrf((7000.0, 0.0, 0.0), (0.0, 7.5, 0.0), datetime(2026, 1, 1))  # noqa: DTZ001


def test_implausible_eop_units_rejected() -> None:
    with pytest.raises(av.InvalidArgumentError, match="radians"):
        av.teme_to_itrf(
            (7000.0, 0.0, 0.0),
            (0.0, 7.5, 0.0),
            datetime(2026, 1, 1, tzinfo=UTC),
            av.EarthOrientation(polar_motion_x_rad=0.3),  # arcseconds passed as radians
        )


@pytest.mark.parametrize("hours_from_epoch", [-24.0, -6.0, 0.0, 1.5, 6.0, 24.0])
def test_end_to_end_iss_itrf_matches_skyfield(hours_from_epoch: float) -> None:
    """TLE → SGP4 → TEME → ITRF, against Skyfield + python-sgp4 for the same satellite.

    Remaining differences, each bounded independently:
      * epoch representation: our epoch and python-sgp4's differ by < 1 µs (see
        ParserMatchesTwoline2rvBitForBit), so |Δr| ≤ |v| · 1 µs ≈ 8e-6 km;
      * velocity transport term, removed with the same prediction as above.
    """
    ts = load.timescale(builtin=True)
    sat = EarthSatellite(ISS_LINE1, ISS_LINE2, "ISS (ZARYA)", ts)
    prop = av.Sgp4Propagator(av.parse_tle(ISS_LINE1, ISS_LINE2))

    epoch = av.julian_date_to_datetime(prop.elements.epoch)
    when = epoch + timedelta(hours=hours_from_epoch)
    t = ts.from_datetime(when)

    r_sky_au, v_sky_au_d, error = sat.ITRF_position_velocity_error(t)
    assert error is None
    r_sky = np.asarray(r_sky_au) * AU_KM
    v_sky = np.asarray(v_sky_au_d) * AU_KM / DAY_S

    sample = av.propagate(prop, when)
    assert sample.ok
    eop = av.EarthOrientation(ut1_minus_utc_s=float(t.dut1))
    r_av, v_av = (
        np.array(x)
        for x in av.teme_to_itrf(
            sample.position_teme_km, sample.velocity_teme_km_s, when, eop, av.TemeEquinox.GMST82
        )
    )

    speed = np.linalg.norm(v_av)
    assert np.linalg.norm(r_sky - r_av) <= speed * 1e-6 + 1e-9

    jd = av.to_julian_date(when)
    theta_dot = gmst82_rate_rad_s(av.julian_centuries_since_j2000(jd))
    predicted = -(theta_dot - av.earth_rotation_rate(0.0)) * np.cross([0.0, 0.0, 1.0], r_av)
    # Velocity changes by at most |a|·1 µs ≈ 8e-9 km/s from the epoch offset.
    assert np.abs((v_sky - v_av) - predicted).max() <= 1e-8
