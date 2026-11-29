"""
AstroVision orbital engine (C++). Use the astrovision_engine package, not _core.
"""

from __future__ import annotations

import collections.abc
import typing

import numpy
import numpy.typing

__all__: list[str] = [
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
    "TemeEquinox",
    "earth_rotation_rate",
    "find_passes_unix_ns",
    "geodetic_to_itrf",
    "gmst_iau82",
    "is_sunlit",
    "itrf_to_geodetic",
    "itrf_to_teme_unix_ns",
    "julian_centuries_since_j2000",
    "julian_date_from_calendar",
    "julian_date_from_unix_ns",
    "julian_date_to_unix_ns",
    "look_angles",
    "normalize_international_designator",
    "parse_ccsds_epoch",
    "parse_omm",
    "parse_tle",
    "sun_look_angles_unix_ns",
    "sun_position_mod_km",
    "teme_to_itrf_unix_ns",
    "teme_to_pef_angle",
]

class AstroVisionError(RuntimeError):
    pass

class InvalidArgumentError(AstroVisionError, ValueError):
    pass

class ParseError(AstroVisionError, ValueError):
    pass

class InvalidElementsError(AstroVisionError, ValueError):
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

class MeanElements:
    """
    GP mean elements (SGP4/WGS-72), in published units.
    """
    @property
    def arg_perigee_deg(self) -> float: ...
    @property
    def bstar(self) -> float: ...
    @property
    def catalog_number(self) -> int: ...
    @property
    def classification(self) -> str: ...
    @property
    def eccentricity(self) -> float: ...
    @property
    def element_set_number(self) -> int: ...
    @property
    def ephemeris_type(self) -> int: ...
    @property
    def epoch(self) -> JulianDate:
        """
        Element epoch (UTC).
        """
    @property
    def inclination_deg(self) -> float: ...
    @property
    def international_designator(self) -> str: ...
    @property
    def mean_anomaly_deg(self) -> float: ...
    @property
    def mean_motion_ddot(self) -> float: ...
    @property
    def mean_motion_dot(self) -> float: ...
    @property
    def mean_motion_rev_per_day(self) -> float: ...
    @property
    def raan_deg(self) -> float: ...
    @property
    def revolution_number(self) -> int: ...

class Sgp4Gravity:
    """
    Members:

      WGS72

      WGS72_OLD

      WGS84
    """

    WGS72: typing.ClassVar[Sgp4Gravity]
    WGS72_OLD: typing.ClassVar[Sgp4Gravity]
    WGS84: typing.ClassVar[Sgp4Gravity]
    __members__: typing.ClassVar[dict[str, Sgp4Gravity]]
    @typing.overload
    def __eq__(self, other: Sgp4Gravity) -> bool: ...
    @typing.overload
    def __eq__(self, other: typing.Any) -> bool: ...
    def __getstate__(self) -> int: ...
    def __hash__(self) -> int: ...
    def __index__(self) -> int: ...
    def __init__(self, value: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __int__(self) -> int: ...
    @typing.overload
    def __ne__(self, other: Sgp4Gravity) -> bool: ...
    @typing.overload
    def __ne__(self, other: typing.Any) -> bool: ...
    def __repr__(self) -> str: ...
    def __setstate__(self, state: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __str__(self) -> str: ...
    @property
    def name(self) -> str: ...
    @property
    def value(self) -> int: ...

class Sgp4Mode:
    """
    Members:

      AFSPC

      IMPROVED
    """

    AFSPC: typing.ClassVar[Sgp4Mode]
    IMPROVED: typing.ClassVar[Sgp4Mode]
    __members__: typing.ClassVar[dict[str, Sgp4Mode]]
    @typing.overload
    def __eq__(self, other: Sgp4Mode) -> bool: ...
    @typing.overload
    def __eq__(self, other: typing.Any) -> bool: ...
    def __getstate__(self) -> int: ...
    def __hash__(self) -> int: ...
    def __index__(self) -> int: ...
    def __init__(self, value: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __int__(self) -> int: ...
    @typing.overload
    def __ne__(self, other: Sgp4Mode) -> bool: ...
    @typing.overload
    def __ne__(self, other: typing.Any) -> bool: ...
    def __repr__(self) -> str: ...
    def __setstate__(self, state: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __str__(self) -> str: ...
    @property
    def name(self) -> str: ...
    @property
    def value(self) -> int: ...

class Sgp4Status:
    """
    Members:

      OK

      MEAN_ECCENTRICITY_OUT_OF_RANGE

      MEAN_MOTION_NON_POSITIVE

      PERTURBED_ECCENTRICITY_OUT_OF_RANGE

      SEMI_LATUS_RECTUM_NEGATIVE

      DECAYED
    """

    DECAYED: typing.ClassVar[Sgp4Status]
    MEAN_ECCENTRICITY_OUT_OF_RANGE: typing.ClassVar[Sgp4Status]
    MEAN_MOTION_NON_POSITIVE: typing.ClassVar[Sgp4Status]
    OK: typing.ClassVar[Sgp4Status]
    PERTURBED_ECCENTRICITY_OUT_OF_RANGE: typing.ClassVar[Sgp4Status]
    SEMI_LATUS_RECTUM_NEGATIVE: typing.ClassVar[Sgp4Status]
    __members__: typing.ClassVar[dict[str, Sgp4Status]]
    @typing.overload
    def __eq__(self, other: Sgp4Status) -> bool: ...
    @typing.overload
    def __eq__(self, other: typing.Any) -> bool: ...
    def __getstate__(self) -> int: ...
    def __hash__(self) -> int: ...
    def __index__(self) -> int: ...
    def __init__(self, value: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __int__(self) -> int: ...
    @typing.overload
    def __ne__(self, other: Sgp4Status) -> bool: ...
    @typing.overload
    def __ne__(self, other: typing.Any) -> bool: ...
    def __repr__(self) -> str: ...
    def __setstate__(self, state: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __str__(self) -> str: ...
    @property
    def name(self) -> str: ...
    @property
    def value(self) -> int: ...

class Sgp4Sample:
    """
    One SGP4 result. TEME position/velocity are NaN unless ok.
    """
    @property
    def ok(self) -> bool: ...
    @property
    def position_teme_km(self) -> tuple[float, float, float]: ...
    @property
    def status(self) -> Sgp4Status: ...
    @property
    def velocity_teme_km_s(self) -> tuple[float, float, float]: ...

class MeanOrbit:
    """
    Mean-orbit quantities as SGP4 derives them (WGS-72).

    Altitudes are above the WGS-72 equatorial radius,
    not geodetic heights.
    """
    @property
    def apogee_altitude_km(self) -> float: ...
    @property
    def deep_space(self) -> bool: ...
    @property
    def mean_motion_brouwer_rad_min(self) -> float: ...
    @property
    def perigee_altitude_km(self) -> float: ...
    @property
    def period_min(self) -> float: ...
    @property
    def semi_major_axis_km(self) -> float: ...

class Sgp4Propagator:
    """
    SGP4 propagator for one element set (immutable, thread-safe).
    """
    def __init__(
        self, elements: MeanElements, gravity: Sgp4Gravity = ..., mode: Sgp4Mode = ...
    ) -> None: ...
    def minutes_since_epoch_unix_ns(
        self, unix_ns: typing.SupportsInt | typing.SupportsIndex
    ) -> float: ...
    def propagate_checked_minutes(
        self, minutes_since_epoch: typing.SupportsFloat | typing.SupportsIndex
    ) -> Sgp4Sample:
        """
        Like propagate_minutes, but an SGP4 failure is permanent: once SGP4 has failed
        between the epoch and t, t reports that failure (see sgp4.hpp).
        """
    def propagate_checked_unix_ns(
        self, unix_ns: typing.SupportsInt | typing.SupportsIndex
    ) -> Sgp4Sample: ...
    def propagate_minutes(
        self, minutes_since_epoch: typing.SupportsFloat | typing.SupportsIndex
    ) -> Sgp4Sample: ...
    def propagate_unix_ns(
        self, unix_ns: typing.SupportsInt | typing.SupportsIndex
    ) -> Sgp4Sample: ...
    @property
    def elements(self) -> MeanElements: ...
    @property
    def mean_orbit(self) -> MeanOrbit: ...

class TemeEquinox:
    """
    Members:

      GMST82_KINEMATIC

      GMST82
    """

    GMST82: typing.ClassVar[TemeEquinox]
    GMST82_KINEMATIC: typing.ClassVar[TemeEquinox]
    __members__: typing.ClassVar[dict[str, TemeEquinox]]
    @typing.overload
    def __eq__(self, other: TemeEquinox) -> bool: ...
    @typing.overload
    def __eq__(self, other: typing.Any) -> bool: ...
    def __getstate__(self) -> int: ...
    def __hash__(self) -> int: ...
    def __index__(self) -> int: ...
    def __init__(self, value: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __int__(self) -> int: ...
    @typing.overload
    def __ne__(self, other: TemeEquinox) -> bool: ...
    @typing.overload
    def __ne__(self, other: typing.Any) -> bool: ...
    def __repr__(self) -> str: ...
    def __setstate__(self, state: typing.SupportsInt | typing.SupportsIndex) -> None: ...
    def __str__(self) -> str: ...
    @property
    def name(self) -> str: ...
    @property
    def value(self) -> int: ...

class EarthOrientation:
    """
    IERS Earth orientation parameters (SI units: s, rad).
    """
    def __init__(
        self,
        ut1_minus_utc_s: typing.SupportsFloat | typing.SupportsIndex = 0.0,
        polar_motion_x_rad: typing.SupportsFloat | typing.SupportsIndex = 0.0,
        polar_motion_y_rad: typing.SupportsFloat | typing.SupportsIndex = 0.0,
        length_of_day_s: typing.SupportsFloat | typing.SupportsIndex = 0.0,
    ) -> None: ...
    @property
    def length_of_day_s(self) -> float: ...
    @property
    def polar_motion_x_rad(self) -> float: ...
    @property
    def polar_motion_y_rad(self) -> float: ...
    @property
    def ut1_minus_utc_s(self) -> float: ...

class Geodetic:
    """
    WGS-84 geodetic coordinates (radians, km).
    """
    @staticmethod
    def from_degrees(
        latitude_deg: typing.SupportsFloat | typing.SupportsIndex,
        longitude_deg: typing.SupportsFloat | typing.SupportsIndex,
        height_km: typing.SupportsFloat | typing.SupportsIndex = 0.0,
    ) -> Geodetic: ...
    def __init__(
        self,
        latitude_rad: typing.SupportsFloat | typing.SupportsIndex,
        longitude_rad: typing.SupportsFloat | typing.SupportsIndex,
        height_km: typing.SupportsFloat | typing.SupportsIndex = 0.0,
    ) -> None: ...
    def __repr__(self) -> str: ...
    @property
    def height_km(self) -> float: ...
    @property
    def latitude_rad(self) -> float: ...
    @property
    def longitude_rad(self) -> float: ...

class Observer:
    """
    Ground observer on the WGS-84 ellipsoid.
    """
    def __init__(self, site: Geodetic) -> None: ...
    @property
    def position_itrf_km(self) -> tuple[float, float, float]: ...
    @property
    def site(self) -> Geodetic: ...

class LookAngles:
    """
    Geometric look angles (no refraction). Azimuth from north via east.
    """
    @property
    def azimuth_rad(self) -> float: ...
    @property
    def elevation_rad(self) -> float: ...
    @property
    def enu_km(self) -> tuple[float, float, float]: ...
    @property
    def range_km(self) -> float: ...
    @property
    def range_rate_km_s(self) -> float: ...

class BatchPositions:
    """
    Earth-fixed states of a batch at one instant, as NumPy
    arrays in batch order. Rows whose status is not 0 (OK)
    are NaN.
    """
    @property
    def height_km(self) -> numpy.typing.NDArray[numpy.float64]: ...
    @property
    def latitude_rad(self) -> numpy.typing.NDArray[numpy.float64]: ...
    @property
    def longitude_rad(self) -> numpy.typing.NDArray[numpy.float64]: ...
    @property
    def position_itrf_km(self) -> numpy.typing.NDArray[numpy.float64]: ...
    @property
    def status(self) -> numpy.typing.NDArray[numpy.uint8]: ...
    @property
    def velocity_itrf_km_s(self) -> numpy.typing.NDArray[numpy.float64]: ...

class BatchSky:
    """
    Look angles and illumination of a batch from one observer at one
    instant (NumPy arrays, batch order). NaN where status is not 0.
    """
    @property
    def azimuth_rad(self) -> numpy.typing.NDArray[numpy.float64]: ...
    @property
    def elevation_rad(self) -> numpy.typing.NDArray[numpy.float64]: ...
    @property
    def range_km(self) -> numpy.typing.NDArray[numpy.float64]: ...
    @property
    def range_rate_km_s(self) -> numpy.typing.NDArray[numpy.float64]: ...
    @property
    def status(self) -> numpy.typing.NDArray[numpy.uint8]: ...
    @property
    def sunlit(self) -> numpy.typing.NDArray[numpy.bool]: ...

class PropagatorBatch:
    """
    Many satellites at one instant in a single engine call
    (checked SGP4 -> TEME -> ITRF -> geodetic).
    """
    def __init__(self, propagators: collections.abc.Sequence[Sgp4Propagator]) -> None: ...
    def __len__(self) -> int: ...
    def positions_at_unix_ns(
        self,
        unix_ns: typing.SupportsInt | typing.SupportsIndex,
        eop: EarthOrientation = ...,
        equinox: TemeEquinox = ...,
    ) -> BatchPositions: ...
    def sky_at_unix_ns(
        self,
        observer: Observer,
        unix_ns: typing.SupportsInt | typing.SupportsIndex,
        eop: EarthOrientation = ...,
        equinox: TemeEquinox = ...,
    ) -> BatchSky: ...

class PassPoint:
    @property
    def azimuth_rad(self) -> float: ...
    @property
    def elevation_rad(self) -> float: ...
    @property
    def range_km(self) -> float: ...
    @property
    def unix_ns(self) -> int: ...

class Pass:
    @property
    def culmination(self) -> PassPoint: ...
    @property
    def ends_after_window(self) -> bool: ...
    @property
    def rise(self) -> PassPoint: ...
    @property
    def set(self) -> PassPoint: ...
    @property
    def starts_before_window(self) -> bool: ...
    @property
    def sunlit_at_culmination(self) -> bool: ...
    @property
    def visible(self) -> bool: ...
    @property
    def visible_from_unix_ns(self) -> int | None: ...
    @property
    def visible_until_unix_ns(self) -> int | None: ...

class PassSearch:
    @property
    def passes(self) -> list[Pass]: ...
    @property
    def status(self) -> Sgp4Status: ...
    @property
    def step_s(self) -> float: ...
    @property
    def stopped_at_unix_ns(self) -> int | None: ...

def earth_rotation_rate(
    length_of_day_s: typing.SupportsFloat | typing.SupportsIndex = 0.0,
) -> float:
    """
    Earth's inertial rotation rate including the LOD correction [rad/s].
    """

def find_passes_unix_ns(
    propagator: Sgp4Propagator,
    observer: Observer,
    start_unix_ns: typing.SupportsInt | typing.SupportsIndex,
    end_unix_ns: typing.SupportsInt | typing.SupportsIndex,
    min_elevation_rad: typing.SupportsFloat | typing.SupportsIndex = 0.0,
    twilight_sun_elevation_rad: typing.SupportsFloat | typing.SupportsIndex = -0.10471975511965977,
    visibility_step_s: typing.SupportsFloat | typing.SupportsIndex = 10.0,
    eop: EarthOrientation = ...,
    equinox: TemeEquinox = ...,
) -> PassSearch:
    """
    Predict passes over [start, end] (see passes.hpp). Times as Unix ns.
    """

def geodetic_to_itrf(site: Geodetic) -> tuple[float, float, float]:
    """
    WGS-84 geodetic -> ITRF position [km].
    """

def gmst_iau82(jd_ut1: JulianDate) -> float:
    """
    Greenwich Mean Sidereal Time (IAU-82) in radians, in [0, 2*pi).
    """

def is_sunlit(
    r_sat_km: tuple[
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
    ],
    r_sun_km: tuple[
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
    ],
) -> bool:
    """
    Sun-centre visible from the satellite (Earth as a sphere); vectors in one frame.
    """

def itrf_to_geodetic(
    position_itrf_km: tuple[
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
    ],
) -> Geodetic:
    """
    ITRF position [km] -> WGS-84 geodetic (exact inverse).
    """

def itrf_to_teme_unix_ns(
    position_itrf_km: tuple[
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
    ],
    velocity_itrf_km_s: tuple[
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
    ],
    unix_ns: typing.SupportsInt | typing.SupportsIndex,
    eop: EarthOrientation = ...,
    equinox: TemeEquinox = ...,
) -> tuple[tuple[float, float, float], tuple[float, float, float]]:
    """
    ITRF -> TEME. Returns (position_teme_km, velocity_teme_km_s).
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

def look_angles(
    observer: Observer,
    position_itrf_km: tuple[
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
    ],
    velocity_itrf_km_s: tuple[
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
    ],
) -> LookAngles:
    """
    Azimuth, elevation, range and range-rate of an ITRF state seen from `observer`.
    """

def normalize_international_designator(text: str) -> str:
    """
    Canonical COSPAR designator 'YYYY-NNNP[PP]' from TLE or OMM form.
    """

def parse_ccsds_epoch(text: str) -> JulianDate:
    """
    CCSDS UTC epoch (calendar or ordinal form) -> JulianDate.
    """

def parse_omm(fields: collections.abc.Mapping[str, str]) -> MeanElements:
    """
    Mean elements from one OMM record given as {CCSDS keyword: value text}.

    Pass the original decimal text, e.g. from
    json.loads(..., parse_float=str, parse_int=str).
    Raises ParseError or InvalidElementsError.
    """

def parse_tle(line1: str, line2: str, verify_checksum: bool = True) -> MeanElements:
    """
    Parses a two-line element set. Raises ParseError or InvalidElementsError.
    """

def sun_look_angles_unix_ns(
    observer: Observer,
    unix_ns: typing.SupportsInt | typing.SupportsIndex,
    eop: EarthOrientation = ...,
    equinox: TemeEquinox = ...,
) -> LookAngles: ...
def sun_position_mod_km(jd_ut1: JulianDate) -> tuple[float, float, float]:
    """
    Geocentric Sun [km], mean equator and equinox of date (Vallado Alg. 29, ~0.01 deg).
    """

def teme_to_itrf_unix_ns(
    position_teme_km: tuple[
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
    ],
    velocity_teme_km_s: tuple[
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
        typing.SupportsFloat | typing.SupportsIndex,
    ],
    unix_ns: typing.SupportsInt | typing.SupportsIndex,
    eop: EarthOrientation = ...,
    equinox: TemeEquinox = ...,
) -> tuple[tuple[float, float, float], tuple[float, float, float]]:
    """
    TEME -> ITRF. Returns (position_itrf_km, velocity_itrf_km_s).
    """

def teme_to_pef_angle(jd_ut1: JulianDate, equinox: TemeEquinox = ...) -> float:
    """
    Angle theta of ROT3(theta) taking TEME to PEF [rad].
    """

__version__: str = "0.1.0"
