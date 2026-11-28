"""AstroVision orbital engine.

Python interface to the C++ ``astrovision_core`` library. All orbital mathematics lives in C++;
this module only adapts Python types (notably timezone-aware ``datetime``) to the engine.

Times are UTC. Naive ``datetime`` objects are rejected rather than silently interpreted as
local time.
"""

from __future__ import annotations

from datetime import UTC, datetime, timedelta

from ._core import (
    AstroVisionError,
    InvalidArgumentError,
    JulianDate,
    __version__,
    gmst_iau82,
    julian_centuries_since_j2000,
    julian_date_from_calendar,
    julian_date_from_unix_ns,
    julian_date_to_unix_ns,
)

__all__ = [
    "AstroVisionError",
    "InvalidArgumentError",
    "JulianDate",
    "__version__",
    "datetime_to_unix_ns",
    "gmst_iau82",
    "julian_centuries_since_j2000",
    "julian_date_from_calendar",
    "julian_date_from_unix_ns",
    "julian_date_to_datetime",
    "julian_date_to_unix_ns",
    "to_julian_date",
]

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
