"""AstroVision orbital engine.

Python interface to the C++ ``astrovision_core`` library. All orbital mathematics lives in C++;
this module only adapts Python types (notably timezone-aware ``datetime``) to the engine.

Times are UTC. Naive ``datetime`` objects are rejected rather than silently interpreted as
local time.
"""

from __future__ import annotations

import math
from datetime import UTC, datetime, timedelta

from ._core import (
    AstroVisionError,
    BatchPositions,
    BatchSky,
    EarthOrientation,
    Geodetic,
    InvalidArgumentError,
    InvalidElementsError,
    JulianDate,
    LookAngles,
    MeanElements,
    MeanOrbit,
    Observer,
    ParseError,
    Pass,
    PassPoint,
    PassSearch,
    PropagatorBatch,
    Sgp4Gravity,
    Sgp4Mode,
    Sgp4Propagator,
    Sgp4Sample,
    Sgp4Status,
    TemeEquinox,
    __version__,
    earth_rotation_rate,
    find_passes_unix_ns,
    geodetic_to_itrf,
    gmst_iau82,
    is_sunlit,
    itrf_to_geodetic,
    itrf_to_teme_unix_ns,
    julian_centuries_since_j2000,
    julian_date_from_calendar,
    julian_date_from_unix_ns,
    julian_date_to_unix_ns,
    look_angles,
    normalize_international_designator,
    parse_ccsds_epoch,
    parse_omm,
    parse_tle,
    sun_look_angles_unix_ns,
    sun_position_mod_km,
    teme_to_itrf_unix_ns,
    teme_to_pef_angle,
)

__all__ = [
    "AstroVisionError",
    "BatchPositions",
    "BatchSky",
    "EarthOrientation",
    "Geodetic",
    "InvalidArgumentError",
    "InvalidElementsError",
    "JulianDate",
    "LookAngles",
    "MeanElements",
    "MeanOrbit",
    "Observer",
    "ParseError",
    "Pass",
    "PassPoint",
    "PassSearch",
    "PropagatorBatch",
    "Sgp4Gravity",
    "Sgp4Mode",
    "Sgp4Propagator",
    "Sgp4Sample",
    "Sgp4Status",
    "StateVector",
    "TemeEquinox",
    "__version__",
    "datetime_to_unix_ns",
    "earth_rotation_rate",
    "find_passes",
    "find_passes_unix_ns",
    "geodetic_to_itrf",
    "gmst_iau82",
    "is_sunlit",
    "itrf_to_geodetic",
    "itrf_to_teme",
    "itrf_to_teme_unix_ns",
    "julian_centuries_since_j2000",
    "julian_date_from_calendar",
    "julian_date_from_unix_ns",
    "julian_date_to_datetime",
    "julian_date_to_unix_ns",
    "look_angles",
    "normalize_international_designator",
    "parse_ccsds_epoch",
    "parse_omm",
    "parse_tle",
    "positions_at",
    "propagate",
    "propagate_checked",
    "sky_at",
    "sun_look_angles",
    "sun_look_angles_unix_ns",
    "sun_position_mod_km",
    "teme_to_itrf",
    "teme_to_itrf_unix_ns",
    "teme_to_pef_angle",
    "to_julian_date",
    "unix_ns_to_datetime",
]

Vector3 = tuple[float, float, float]
StateVector = tuple[Vector3, Vector3]
"""(position_km, velocity_km_s)"""

_UNIX_EPOCH = datetime(1970, 1, 1, tzinfo=UTC)


def datetime_to_unix_ns(dt: datetime) -> int:
    """Exact integer nanoseconds since the Unix epoch for a timezone-aware datetime.

    Raises:
        InvalidArgumentError: if ``dt`` is naive (has no tzinfo).
    """
    if dt.tzinfo is None or dt.utcoffset() is None:
        raise InvalidArgumentError(
            "naive datetime rejected: pass a timezone-aware datetime (e.g. tzinfo=UTC)"
        )
    delta = dt.astimezone(UTC) - _UNIX_EPOCH
    # Integer arithmetic only; float total_seconds() would lose sub-microsecond precision.
    return (delta.days * 86_400 + delta.seconds) * 1_000_000_000 + delta.microseconds * 1_000


def to_julian_date(dt: datetime) -> JulianDate:
    """Two-part Julian date (UTC scale) for a timezone-aware datetime."""
    return julian_date_from_unix_ns(datetime_to_unix_ns(dt))


def julian_date_to_datetime(jd: JulianDate) -> datetime:
    """UTC datetime for a Julian date, truncated to microseconds (datetime's resolution)."""
    ns = julian_date_to_unix_ns(jd)
    return _UNIX_EPOCH + timedelta(microseconds=ns // 1_000)


def propagate(propagator: Sgp4Propagator, when: datetime) -> Sgp4Sample:
    """SGP4 state in TEME at a timezone-aware instant."""
    return propagator.propagate_unix_ns(datetime_to_unix_ns(when))


def propagate_checked(propagator: Sgp4Propagator, when: datetime) -> Sgp4Sample:
    """SGP4 state in TEME, where an SGP4 failure (e.g. decay) is permanent.

    Use this for anything shown to users: raw SGP4 can report "ok" again after a decay,
    with meaningless positions. See Sgp4Propagator::propagate_checked in sgp4.hpp.
    """
    return propagator.propagate_checked_unix_ns(datetime_to_unix_ns(when))


def positions_at(
    batch: PropagatorBatch,
    when: datetime,
    eop: EarthOrientation | None = None,
    equinox: TemeEquinox = TemeEquinox.GMST82_KINEMATIC,
) -> BatchPositions:
    """Earth-fixed positions of every satellite in `batch` at a timezone-aware instant."""
    return batch.positions_at_unix_ns(
        datetime_to_unix_ns(when), eop if eop is not None else EarthOrientation(), equinox
    )


def teme_to_itrf(
    position_teme_km: Vector3,
    velocity_teme_km_s: Vector3,
    when: datetime,
    eop: EarthOrientation | None = None,
    equinox: TemeEquinox = TemeEquinox.GMST82_KINEMATIC,
) -> StateVector:
    """TEME → ITRF (Earth-fixed) at a timezone-aware instant. See engine frames.hpp."""
    return teme_to_itrf_unix_ns(
        position_teme_km,
        velocity_teme_km_s,
        datetime_to_unix_ns(when),
        eop if eop is not None else EarthOrientation(),
        equinox,
    )


def itrf_to_teme(
    position_itrf_km: Vector3,
    velocity_itrf_km_s: Vector3,
    when: datetime,
    eop: EarthOrientation | None = None,
    equinox: TemeEquinox = TemeEquinox.GMST82_KINEMATIC,
) -> StateVector:
    """ITRF → TEME at a timezone-aware instant (exact inverse of teme_to_itrf)."""
    return itrf_to_teme_unix_ns(
        position_itrf_km,
        velocity_itrf_km_s,
        datetime_to_unix_ns(when),
        eop if eop is not None else EarthOrientation(),
        equinox,
    )


def sky_at(
    batch: PropagatorBatch,
    observer: Observer,
    when: datetime,
    eop: EarthOrientation | None = None,
    equinox: TemeEquinox = TemeEquinox.GMST82_KINEMATIC,
) -> BatchSky:
    """Every satellite in `batch` as seen by `observer` at a timezone-aware instant."""
    return batch.sky_at_unix_ns(
        observer,
        datetime_to_unix_ns(when),
        eop if eop is not None else EarthOrientation(),
        equinox,
    )


def sun_look_angles(
    observer: Observer,
    when: datetime,
    eop: EarthOrientation | None = None,
    equinox: TemeEquinox = TemeEquinox.GMST82_KINEMATIC,
) -> LookAngles:
    """The Sun as seen by `observer` (geometric; no refraction)."""
    return sun_look_angles_unix_ns(
        observer, datetime_to_unix_ns(when), eop if eop is not None else EarthOrientation(), equinox
    )


def find_passes(
    propagator: Sgp4Propagator,
    observer: Observer,
    start: datetime,
    end: datetime,
    min_elevation_deg: float = 0.0,
    twilight_sun_elevation_deg: float = -6.0,
    visibility_step_s: float = 10.0,
    eop: EarthOrientation | None = None,
    equinox: TemeEquinox = TemeEquinox.GMST82_KINEMATIC,
) -> PassSearch:
    """Passes of `propagator` over `observer` between two timezone-aware instants."""
    return find_passes_unix_ns(
        propagator,
        observer,
        datetime_to_unix_ns(start),
        datetime_to_unix_ns(end),
        math.radians(min_elevation_deg),
        math.radians(twilight_sun_elevation_deg),
        visibility_step_s,
        eop if eop is not None else EarthOrientation(),
        equinox,
    )


def unix_ns_to_datetime(ns: int) -> datetime:
    """UTC datetime for integer Unix nanoseconds (truncated to microseconds)."""
    return _UNIX_EPOCH + timedelta(microseconds=ns // 1_000)
