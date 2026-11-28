"""
AstroVision orbital engine (C++). Use the astrovision_engine package, not _core.
"""

from __future__ import annotations

import typing

__all__: list[str] = [
    "AstroVisionError",
    "InvalidArgumentError",
    "JulianDate",
    "gmst_iau82",
    "julian_centuries_since_j2000",
    "julian_date_from_calendar",
    "julian_date_from_unix_ns",
    "julian_date_to_unix_ns",
]

class AstroVisionError(RuntimeError):
    pass

class InvalidArgumentError(AstroVisionError, ValueError):
    pass

class JulianDate:
    """
    Two-part Julian date: `whole` (JD at 0h, ends in .5) + `fraction` of day in [0, 1).
    """
    def __eq__(self, arg0: typing.Any) -> typing.Any: ...
    def __hash__(self) -> int: ...
    def __init__(
        self,
        whole: typing.SupportsFloat | typing.SupportsIndex,
        fraction: typing.SupportsFloat | typing.SupportsIndex,
    ) -> None: ...
    def __repr__(self) -> str: ...
    def days_since(self, earlier: JulianDate) -> float:
        """
        Days elapsed since `earlier`, computed part by part to keep precision.
        """
    @property
    def fraction(self) -> float: ...
    @property
    def value(self) -> float:
        """
        Single-double JD (only ~40 µs resolution).
        """
    @property
    def whole(self) -> float: ...

def gmst_iau82(jd_ut1: JulianDate) -> float:
    """
    Greenwich Mean Sidereal Time (IAU-82) in radians, in [0, 2*pi).
    """

def julian_centuries_since_j2000(jd: JulianDate) -> float:
    """
    Julian centuries since J2000.0 (JD 2451545.0).
    """

def julian_date_from_calendar(
    year: typing.SupportsInt | typing.SupportsIndex,
    month: typing.SupportsInt | typing.SupportsIndex,
    day: typing.SupportsInt | typing.SupportsIndex,
    hour: typing.SupportsInt | typing.SupportsIndex = 0,
    minute: typing.SupportsInt | typing.SupportsIndex = 0,
    second: typing.SupportsFloat | typing.SupportsIndex = 0.0,
) -> JulianDate:
    """
    Julian date from UTC calendar components. Raises InvalidArgumentError if invalid.
    """

def julian_date_from_unix_ns(unix_ns: typing.SupportsInt | typing.SupportsIndex) -> JulianDate:
    """
    Julian date (UTC) from integer nanoseconds since 1970-01-01T00:00:00Z.
    """

def julian_date_to_unix_ns(jd: JulianDate) -> int:
    """
    Nanoseconds since the Unix epoch (UTC) for a Julian date.
    """

__version__: str = "0.1.0"
