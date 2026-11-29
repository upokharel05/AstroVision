"""Response models. Units are in the field names; angles are in degrees at the API edge."""

from __future__ import annotations

from datetime import datetime
from typing import Literal

from pydantic import BaseModel, Field

from ..domain.freshness import Freshness
from ..services.propagation import EOP_NOTE

Sgp4StatusName = Literal[
    "OK",
    "MEAN_ECCENTRICITY_OUT_OF_RANGE",
    "MEAN_MOTION_NON_POSITIVE",
    "PERTURBED_ECCENTRICITY_OUT_OF_RANGE",
    "SEMI_LATUS_RECTUM_NEGATIVE",
    "DECAYED",
]


class Computed(BaseModel):
    """Marks every position as calculated, never measured."""

    calculated: Literal[True] = True
    method: str = (
        "SGP4 propagation (Vallado et al. 2006, AIAA 2006-6753) of public GP mean elements. "
        "Calculated position, not spacecraft telemetry."
    )
    earth_orientation: str = EOP_NOTE


class FreshnessInfo(BaseModel):
    evaluated_at: datetime
    element_age_days: float = Field(description="Evaluation time minus element epoch (signed).")
    status: Freshness


class Provenance(BaseModel):
    provider: str
    source_group: str
    fetched_at: datetime
    content_sha256: str


class SatelliteSummary(BaseModel):
    norad_id: int
    name: str
    international_designator: str
    epoch: datetime
    inclination_deg: float
    period_min: float
    perigee_altitude_km: float
    apogee_altitude_km: float
    deep_space: bool
    freshness: FreshnessInfo


class SatelliteList(BaseModel):
    total: int
    limit: int
    offset: int
    items: list[SatelliteSummary]


class MeanElementsOut(BaseModel):
    """GP mean elements as published (SGP4/WGS-72 mean elements; not osculating)."""

    epoch: datetime
    mean_motion_rev_per_day: float
    eccentricity: float
    inclination_deg: float
    raan_deg: float
    arg_perigee_deg: float
    mean_anomaly_deg: float
    bstar_per_earth_radii: float
    mean_motion_dot_rev_per_day2: float = Field(description="ṅ/2 as published")
    mean_motion_ddot_rev_per_day3: float = Field(description="n̈/6 as published")
    classification: str
    ephemeris_type: int
    element_set_number: int
    revolution_number: int


class MeanOrbitOut(BaseModel):
    period_min: float
    semi_major_axis_km: float
    perigee_altitude_km: float
    apogee_altitude_km: float
    deep_space: bool
    note: str = (
        "Derived by SGP4 from the mean elements (Brouwer mean motion, WGS-72). Altitudes are "
        "above the WGS-72 equatorial radius, not geodetic heights."
    )


class SatelliteDetail(SatelliteSummary):
    elements: MeanElementsOut
    mean_orbit: MeanOrbitOut
    provenance: Provenance
    raw_omm: dict[str, str] = Field(description="The OMM record exactly as received.")


class Vector3(BaseModel):
    x: float
    y: float
    z: float


class StateVector(BaseModel):
    position_km: Vector3
    velocity_km_s: Vector3


class GeodeticOut(BaseModel):
    latitude_deg: float
    longitude_deg: float
    height_km: float = Field(description="Above the WGS-84 ellipsoid.")


class StateOut(BaseModel):
    norad_id: int
    time: datetime
    sgp4_status: Sgp4StatusName
    teme: StateVector | None
    itrf: StateVector | None
    geodetic: GeodeticOut | None
    element_epoch: datetime
    freshness: FreshnessInfo
    computed: Computed = Computed()


class TrackPointOut(BaseModel):
    time: datetime
    latitude_deg: float
    longitude_deg: float
    height_km: float


class GroundTrackOut(BaseModel):
    norad_id: int
    start: datetime
    end: datetime
    step_s: float
    sgp4_status: Sgp4StatusName = Field(description="OK, or the error that ended the track early.")
    points: list[TrackPointOut]
    element_epoch: datetime
    freshness_at_start: FreshnessInfo
    freshness_at_end: FreshnessInfo
    computed: Computed = Computed()


class ObserverOut(BaseModel):
    latitude_deg: float
    longitude_deg: float
    height_m: float


class LookAnglesOut(BaseModel):
    norad_id: int
    time: datetime
    observer: ObserverOut
    sgp4_status: Sgp4StatusName
    azimuth_deg: float | None = Field(description="From north through east.")
    elevation_deg: float | None = Field(description="Geometric (no atmospheric refraction).")
    range_km: float | None
    range_rate_km_s: float | None = Field(description="Negative while approaching.")
    above_horizon: bool | None
    element_epoch: datetime
    freshness: FreshnessInfo
    computed: Computed = Computed()


class FailedPosition(BaseModel):
    norad_id: int
    sgp4_status: Sgp4StatusName


class PositionsOut(BaseModel):
    """Columnar: entry i of every list describes the same satellite.

    Parallel arrays keep the full catalogue (~10 000 objects) compact to serialise and map
    directly onto GPU point buffers in the globe view.
    """

    time: datetime
    count: int
    norad_id: list[int]
    name: list[str]
    latitude_deg: list[float]
    longitude_deg: list[float]
    height_km: list[float] = Field(description="Above the WGS-84 ellipsoid.")
    x_itrf_km: list[float]
    y_itrf_km: list[float]
    z_itrf_km: list[float]
    freshness: list[Freshness]
    failed: list[FailedPosition] = Field(description="Satellites SGP4 could not place.")
    computed: Computed = Computed()


class FetchOut(BaseModel):
    provider: str
    source_group: str
    outcome: str
    started_at: datetime
    finished_at: datetime
    records_received: int
    records_accepted: int
    records_rejected: int
    records_new: int
    error_message: str


class CatalogStatus(BaseModel):
    evaluated_at: datetime
    satellites: int
    freshness_counts: dict[Freshness, int]
    latest_fetches: list[FetchOut]
