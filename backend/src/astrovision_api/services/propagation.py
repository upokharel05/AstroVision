"""Orbital computations for stored element sets: states, ground tracks, look angles.

All mathematics happens in the C++ engine. This module only chooses inputs, caches immutable
propagators, and converts units at the edge (km/rad → API units).

Earth orientation: no IERS data is applied yet (UT1 ≈ UTC, no polar motion). That error
budget, ≤ ~420 m east-west from DUT1 and ≤ ~15 m from polar motion, is reported in every
response so it is never hidden. See docs/math/frames.md §5.
"""

from __future__ import annotations

import math
import threading
from collections import OrderedDict
from collections.abc import Iterator
from dataclasses import dataclass
from datetime import datetime, timedelta

import astrovision_engine as engine

from ..ingestion.service import decode_stored_fields
from ..storage.models import ElementSet

NO_EOP = engine.EarthOrientation()
EOP_NOTE = (
    "IERS Earth orientation not applied (UT1 = UTC, no polar motion): "
    "up to ~420 m east-west and ~15 m additional ground-position error"
)


class PropagatorCache:
    """Thread-safe LRU of engine propagators, keyed by element-set ID.

    Element sets are immutable once stored and Sgp4Propagator is immutable and thread-safe,
    so a cached instance can serve concurrent requests.
    """

    def __init__(self, capacity: int = 50_000) -> None:
        self._capacity = capacity
        self._items: OrderedDict[int, engine.Sgp4Propagator] = OrderedDict()
        self._lock = threading.Lock()

    def get(self, element_set: ElementSet) -> engine.Sgp4Propagator:
        with self._lock:
            cached = self._items.get(element_set.id)
            if cached is not None:
                self._items.move_to_end(element_set.id)
                return cached
        # Re-parse the exact stored text with the engine: one parser, everywhere.
        prop = engine.Sgp4Propagator(
            engine.parse_omm(decode_stored_fields(element_set.raw_fields_json))
        )
        with self._lock:
            self._items[element_set.id] = prop
            if len(self._items) > self._capacity:
                self._items.popitem(last=False)
        return prop


@dataclass(frozen=True, slots=True)
class GeodeticPoint:
    latitude_deg: float
    longitude_deg: float
    height_km: float


@dataclass(frozen=True, slots=True)
class StateResult:
    time: datetime
    status: engine.Sgp4Status
    position_teme_km: tuple[float, float, float] | None
    velocity_teme_km_s: tuple[float, float, float] | None
    position_itrf_km: tuple[float, float, float] | None
    velocity_itrf_km_s: tuple[float, float, float] | None
    geodetic: GeodeticPoint | None


def _geodetic(position_itrf_km: tuple[float, float, float]) -> GeodeticPoint:
    g = engine.itrf_to_geodetic(position_itrf_km)
    return GeodeticPoint(math.degrees(g.latitude_rad), math.degrees(g.longitude_rad), g.height_km)


def state_at(prop: engine.Sgp4Propagator, when: datetime) -> StateResult:
    sample = engine.propagate(prop, when)
    if not sample.ok:
        return StateResult(when, sample.status, None, None, None, None, None)
    r_itrf, v_itrf = engine.teme_to_itrf(
        sample.position_teme_km, sample.velocity_teme_km_s, when, NO_EOP
    )
    return StateResult(
        when,
        sample.status,
        sample.position_teme_km,
        sample.velocity_teme_km_s,
        r_itrf,
        v_itrf,
        _geodetic(r_itrf),
    )


@dataclass(frozen=True, slots=True)
class TrackPoint:
    time: datetime
    point: GeodeticPoint


def ground_track(
    prop: engine.Sgp4Propagator, start: datetime, end: datetime, step: timedelta
) -> tuple[list[TrackPoint], engine.Sgp4Status]:
    """Sub-satellite points from start to end (inclusive). Stops at the first SGP4 failure
    and returns that status. Otherwise the status is OK."""
    points: list[TrackPoint] = []
    for when in _times(start, end, step):
        s = state_at(prop, when)
        if s.geodetic is None:
            return points, s.status
        points.append(TrackPoint(when, s.geodetic))
    return points, engine.Sgp4Status.OK


def _times(start: datetime, end: datetime, step: timedelta) -> Iterator[datetime]:
    n = int((end - start) / step)
    for k in range(n + 1):
        yield start + k * step
    if start + n * step < end:
        yield end


@dataclass(frozen=True, slots=True)
class LookAnglesResult:
    status: engine.Sgp4Status
    azimuth_deg: float | None
    elevation_deg: float | None
    range_km: float | None
    range_rate_km_s: float | None


def look_angles_at(
    prop: engine.Sgp4Propagator, observer: engine.Observer, when: datetime
) -> LookAnglesResult:
    s = state_at(prop, when)
    if s.position_itrf_km is None or s.velocity_itrf_km_s is None:
        return LookAnglesResult(s.status, None, None, None, None)
    la = engine.look_angles(observer, s.position_itrf_km, s.velocity_itrf_km_s)
    return LookAnglesResult(
        s.status,
        math.degrees(la.azimuth_rad),
        math.degrees(la.elevation_rad),
        la.range_km,
        la.range_rate_km_s,
    )
