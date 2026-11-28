"""Tests for the Python bindings of the engine's time module.

GMST (IAU-82) is checked three ways:
  1. Against the same formula evaluated in exact rational arithmetic (``fractions.Fraction``).
     The engine folds the 876600·3600·T term into 86400·frac(D) (exact, since it is whole
     days plus a day fraction), which leaves no term above ~3.5e6 s. Measured agreement:
     ≤ 3.3e-13 rad over 1950-2100. Evaluating the formula naively gives ~1.7e-11 rad.
  2. Against ``sgp4.propagation.gstime`` (Rhodes' port of Vallado), the same model. gstime takes
     a *single-double* JD, so its input is quantised to ~40 µs. Half an ulp (20 µs) times
     Earth's rotation rate (7.29e-5 rad/s) is ~1.5e-9 rad of reference noise, which is why
     the engine uses a two-part JD.
  3. Against Skyfield's IAU-2000 GMST, a *different* model. IAU-2000 changed the precession
     rate by -0.29965"/cy in longitude (about -0.275"/cy in RA) and has a 0.0145" offset at
     J2000, so the two models diverge linearly with T. Tolerance: 0.02" + 0.3"*|T|.
"""

from __future__ import annotations

import math
from datetime import UTC, datetime, timedelta, timezone
from fractions import Fraction

import astrovision_engine as av
import pytest
from sgp4.propagation import gstime
from skyfield.api import load

ARCSEC = math.pi / (180 * 3600)
EXACT_TOL_RAD = 1e-12  # ~0.2 µas; see module docstring
GSTIME_TOL_RAD = 2e-9  # gstime's single-double JD input noise (see module docstring)


def exact_gmst_iau82(jd: av.JulianDate) -> float:
    """Vallado eq. 3-45 in exact rational arithmetic; only the final conversion rounds."""
    t = ((Fraction(jd.whole) - 2451545) + Fraction(jd.fraction)) / 36525
    seconds = (
        Fraction("67310.54841")
        + (876600 * 3600 + Fraction("8640184.812866")) * t
        + Fraction("0.093104") * t**2
        - Fraction("6.2e-6") * t**3
    )
    return float((seconds / 240) % 360) * math.pi / 180


def angle_diff(a: float, b: float) -> float:
    """Smallest signed difference between two angles in radians."""
    return (a - b + math.pi) % (2 * math.pi) - math.pi


SAMPLE_TIMES = [
    datetime(1957, 10, 4, 19, 28, 34, tzinfo=UTC),
    datetime(1992, 8, 20, 12, 14, tzinfo=UTC),  # Vallado Example 3-5 epoch
    datetime(2000, 1, 1, 12, tzinfo=UTC),
    datetime(2026, 11, 28, 6, 30, 15, 250_000, tzinfo=UTC),
    datetime(2049, 7, 4, 23, 59, 59, tzinfo=UTC),
]


def test_version_comes_from_cmake() -> None:
    assert av.__version__ == "0.1.0"


def test_j2000_julian_date() -> None:
    jd = av.to_julian_date(datetime(2000, 1, 1, 12, tzinfo=UTC))
    assert jd.whole == 2451544.5
    assert jd.fraction == 0.5
    assert jd.value == 2451545.0


def test_timezone_aware_input_is_normalised_to_utc() -> None:
    plus_five_thirty = timezone(timedelta(hours=5, minutes=30))
    local = datetime(2000, 1, 1, 17, 30, tzinfo=plus_five_thirty)  # == 12:00 UTC
    assert av.to_julian_date(local) == av.to_julian_date(datetime(2000, 1, 1, 12, tzinfo=UTC))


def test_naive_datetime_is_rejected() -> None:
    with pytest.raises(av.InvalidArgumentError, match="naive"):
        av.to_julian_date(datetime(2000, 1, 1, 12))  # noqa: DTZ001 - deliberately naive


def test_invalid_calendar_raises_typed_exception_that_is_also_value_error() -> None:
    with pytest.raises(av.InvalidArgumentError):
        av.julian_date_from_calendar(2023, 2, 29)
    with pytest.raises(ValueError):
        av.julian_date_from_calendar(2024, 13, 1)
    with pytest.raises(av.AstroVisionError):
        av.julian_date_from_calendar(2024, 1, 1, 24)


def test_round_trip_datetime_microsecond_exact() -> None:
    for t in SAMPLE_TIMES:
        assert av.julian_date_to_datetime(av.to_julian_date(t)) == t


def test_unix_ns_round_trip_is_nanosecond_exact() -> None:
    for ns in (0, -1, 1, 1_764_312_615_123_456_789, -386_000_000_123_456_789):
        assert av.julian_date_to_unix_ns(av.julian_date_from_unix_ns(ns)) == ns


@pytest.mark.parametrize("t", SAMPLE_TIMES, ids=lambda t: t.isoformat())
def test_gmst_matches_exact_rational_evaluation(t: datetime) -> None:
    jd = av.to_julian_date(t)
    assert abs(angle_diff(av.gmst_iau82(jd), exact_gmst_iau82(jd))) < EXACT_TOL_RAD


@pytest.mark.parametrize("t", SAMPLE_TIMES, ids=lambda t: t.isoformat())
def test_gmst_matches_vallado_gstime(t: datetime) -> None:
    jd = av.to_julian_date(t)
    reference = gstime(jd.whole + jd.fraction)
    assert abs(angle_diff(av.gmst_iau82(jd), reference)) < GSTIME_TOL_RAD


@pytest.mark.parametrize("t", SAMPLE_TIMES, ids=lambda t: t.isoformat())
def test_gmst_close_to_skyfield_iau2000(t: datetime) -> None:
    ts = load.timescale(builtin=True)
    st = ts.from_datetime(t)
    # Feed our model the UT1 Julian date Skyfield uses, so only the model difference remains.
    ut1 = av.JulianDate(math.floor(st.ut1 - 0.5) + 0.5, st.ut1 - (math.floor(st.ut1 - 0.5) + 0.5))
    ours = av.gmst_iau82(ut1)
    skyfield_rad = st.gmst / 24.0 * 2 * math.pi
    tolerance = (0.02 + 0.3 * abs(av.julian_centuries_since_j2000(ut1))) * ARCSEC
    assert abs(angle_diff(ours, skyfield_rad)) < tolerance


def test_julian_date_equality_and_hashing() -> None:
    a = av.JulianDate(2451544.5, 0.5)
    b = av.JulianDate(2451544.5, 0.5)
    assert a == b
    assert hash(a) == hash(b)
    assert len({a, b}) == 1
    assert a != av.JulianDate(2451544.5, 0.25)
    assert (a == "2451545.0") is False  # returns NotImplemented -> falls back to identity
