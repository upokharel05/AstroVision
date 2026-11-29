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
from collections.abc import Callable, Iterator
from dataclasses import dataclass
from datetime import datetime, timedelta
from functools import partial

import astrovision_engine as engine
import numpy as np
import numpy.typing as npt
from sqlalchemy.orm import Session

from ..ingestion.service import decode_stored_fields
from ..storage import repository as repo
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
        self._snapshot: CatalogSnapshot | None = None
        self._lock = threading.Lock()

    def get(self, element_set: ElementSet) -> engine.Sgp4Propagator:
        return self._get(element_set.id, lambda: element_set.raw_fields_json)

    def _lookup(self, element_set_id: int) -> engine.Sgp4Propagator | None:
        with self._lock:
            cached = self._items.get(element_set_id)
            if cached is not None:
                self._items.move_to_end(element_set_id)
            return cached

    def _get(self, element_set_id: int, raw: Callable[[], str]) -> engine.Sgp4Propagator:
        cached = self._lookup(element_set_id)
        if cached is not None:
            return cached
        # Re-parse the exact stored text with the engine: one parser, everywhere.
        prop = engine.Sgp4Propagator(engine.parse_omm(decode_stored_fields(raw())))
        with self._lock:
            self._items[element_set_id] = prop
            if len(self._items) > self._capacity:
                self._items.popitem(last=False)
        return prop

    def snapshot(self, session: Session) -> CatalogSnapshot:
        """The current catalogue as arrays plus an engine batch, rebuilt only on change.

        Validity is checked with a near-free version query (see repo.catalog_version), so a
        request for an unchanged catalogue costs no row loading at all. A rebuild loads raw
        OMM text only for element sets whose propagator isn't cached yet.
        """
        version = repo.catalog_version(session)
        with self._lock:
            if self._snapshot is not None and self._snapshot.version == version:
                return self._snapshot
        rows = repo.current_catalog_rows(session)
        missing = [r.element_set_id for r in rows if self._lookup(r.element_set_id) is None]
        raw = repo.raw_fields_by_id(session, missing)
        props = [
            self._get(r.element_set_id, partial(raw.__getitem__, r.element_set_id)) for r in rows
        ]
        snapshot = CatalogSnapshot(
            version=version,
            norad_id=np.array([r.norad_id for r in rows], dtype=np.int64),
            name=[r.name for r in rows],
            epoch_unix_ns=np.array([r.epoch_unix_ns for r in rows], dtype=np.int64),
            deep_space=np.array([r.deep_space for r in rows], dtype=np.bool_),
            batch=engine.PropagatorBatch(props),
        )
        with self._lock:
            self._snapshot = snapshot
        return snapshot


@dataclass(frozen=True, slots=True)
class CatalogSnapshot:
    """The current catalogue in batch order (sorted by NORAD ID)."""

    version: tuple[int, int, str]
    norad_id: npt.NDArray[np.int64]
    name: list[str]
    epoch_unix_ns: npt.NDArray[np.int64]
    deep_space: npt.NDArray[np.bool_]
    batch: engine.PropagatorBatch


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
    # Checked propagation: once SGP4 has failed (e.g. decay) the failure is permanent.
    # Raw SGP4 can report "ok" again afterwards, with meaningless positions.
    sample = engine.propagate_checked(prop, when)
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


def batch_positions(batch: engine.PropagatorBatch, when: datetime) -> engine.BatchPositions:
    """Every satellite in the batch at one instant (single engine call, checked SGP4)."""
    return engine.positions_at(batch, when, NO_EOP)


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


# ---- Observer analysis (Phase 5) -----------------------------------------------------------

VISIBILITY_NOTE = (
    "Visible = satellite sunlit (Sun-centre line of sight past a spherical Earth, R = 6378.137 "
    "km) and the Sun below the twilight threshold at the observer, sampled every 10 s within "
    "each pass. Elevations are geometric: no atmospheric refraction (~0.57 deg at the horizon). "
    "Brightness (magnitude) is not modelled."
)


def find_passes(
    prop: engine.Sgp4Propagator,
    observer: engine.Observer,
    start: datetime,
    end: datetime,
    min_elevation_deg: float,
    twilight_sun_elevation_deg: float,
) -> engine.PassSearch:
    """Passes over [start, end] (engine: grid scan, every local maximum refined, 1 ms roots)."""
    return engine.find_passes(
        prop,
        observer,
        start,
        end,
        min_elevation_deg=min_elevation_deg,
        twilight_sun_elevation_deg=twilight_sun_elevation_deg,
        eop=NO_EOP,
    )


def sky(
    batch: engine.PropagatorBatch, observer: engine.Observer, when: datetime
) -> engine.BatchSky:
    """Every satellite in the batch as seen by one observer (single engine call)."""
    return engine.sky_at(batch, observer, when, NO_EOP)


def sun_direction_deg(observer: engine.Observer, when: datetime) -> tuple[float, float]:
    """(azimuth, elevation) of the Sun in degrees, geometric."""
    la = engine.sun_look_angles(observer, when, NO_EOP)
    return math.degrees(la.azimuth_rad), math.degrees(la.elevation_rad)
