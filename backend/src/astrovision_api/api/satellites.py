"""Satellite catalogue and orbital computation endpoints."""

from __future__ import annotations

import json
import math
from datetime import datetime, timedelta
from typing import Annotated, cast

import astrovision_engine as engine
import numpy as np
from fastapi import APIRouter, HTTPException, Path, Query, Response, status
from pydantic import AwareDatetime

from ..domain.freshness import Freshness, classify, classify_many
from ..services import propagation as calc
from ..storage import repository as repo
from ..storage.models import ElementSet
from .dependencies import CacheDep, ClockDep, SessionDep, SettingsDep
from .schemas import (
    CatalogStatus,
    FailedPosition,
    FetchOut,
    FreshnessInfo,
    GeodeticOut,
    GroundTrackOut,
    LookAnglesOut,
    MeanElementsOut,
    MeanOrbitOut,
    ObserverOut,
    PositionsOut,
    Provenance,
    SatelliteDetail,
    SatelliteList,
    SatelliteSummary,
    Sgp4StatusName,
    StateOut,
    StateVector,
    TrackPointOut,
    Vector3,
)

router = APIRouter(tags=["satellites"])

NoradId = Annotated[int, Path(ge=1, le=999_999_999, description="NORAD catalogue number")]
OptionalTime = Annotated[
    AwareDatetime | None,
    Query(description="ISO 8601 instant with a timezone (e.g. 2026-11-28T12:00:00Z); default now"),
]


def _status_name(status_value: engine.Sgp4Status) -> Sgp4StatusName:
    """Enum member name as the API literal (the pybind11 stub types .name as str)."""
    return cast(Sgp4StatusName, status_value.name)


def _freshness(es: ElementSet, when: datetime) -> FreshnessInfo:
    age = classify(es.epoch, when, es.deep_space)
    return FreshnessInfo(evaluated_at=when, element_age_days=age.age_days, status=age.freshness)


def _summary(entry: repo.CatalogEntry, now: datetime) -> SatelliteSummary:
    es = entry.elements
    return SatelliteSummary(
        norad_id=entry.satellite.norad_id,
        name=entry.satellite.object_name,
        international_designator=entry.satellite.international_designator,
        epoch=es.epoch,
        inclination_deg=es.inclination_deg,
        period_min=es.period_min,
        perigee_altitude_km=es.perigee_altitude_km,
        apogee_altitude_km=es.apogee_altitude_km,
        deep_space=es.deep_space,
        freshness=_freshness(es, now),
    )


def _entry_or_404(session: SessionDep, norad_id: int) -> repo.CatalogEntry:
    entry = repo.current_entry(session, norad_id)
    if entry is None:
        raise HTTPException(status.HTTP_404_NOT_FOUND, f"no element set for NORAD ID {norad_id}")
    return entry


def _vec(v: tuple[float, float, float]) -> Vector3:
    return Vector3(x=v[0], y=v[1], z=v[2])


def _state_vector(
    r: tuple[float, float, float] | None, v: tuple[float, float, float] | None
) -> StateVector | None:
    if r is None or v is None:
        return None
    return StateVector(position_km=_vec(r), velocity_km_s=_vec(v))


@router.get("/satellites", response_model=SatelliteList)
def list_satellites(
    session: SessionDep,
    clock: ClockDep,
    q: Annotated[
        str | None, Query(max_length=64, description="Name, NORAD ID or designator")
    ] = None,
    limit: Annotated[int, Query(ge=1, le=500)] = 50,
    offset: Annotated[int, Query(ge=0)] = 0,
    sort: Annotated[repo.CatalogSort, Query(description="Result order")] = "norad_id",
) -> SatelliteList:
    now = clock()
    total, entries = repo.search_catalog(session, q, limit, offset, sort)
    return SatelliteList(
        total=total, limit=limit, offset=offset, items=[_summary(e, now) for e in entries]
    )


@router.get("/satellites/{norad_id}", response_model=SatelliteDetail)
def get_satellite(
    norad_id: NoradId, session: SessionDep, clock: ClockDep, cache: CacheDep
) -> SatelliteDetail:
    entry = _entry_or_404(session, norad_id)
    es = entry.elements
    prop = cache.get(es)
    el, orbit = prop.elements, prop.mean_orbit
    return SatelliteDetail(
        **_summary(entry, clock()).model_dump(),
        elements=MeanElementsOut(
            epoch=es.epoch,
            mean_motion_rev_per_day=el.mean_motion_rev_per_day,
            eccentricity=el.eccentricity,
            inclination_deg=el.inclination_deg,
            raan_deg=el.raan_deg,
            arg_perigee_deg=el.arg_perigee_deg,
            mean_anomaly_deg=el.mean_anomaly_deg,
            bstar_per_earth_radii=el.bstar,
            mean_motion_dot_rev_per_day2=el.mean_motion_dot,
            mean_motion_ddot_rev_per_day3=el.mean_motion_ddot,
            classification=el.classification,
            ephemeris_type=el.ephemeris_type,
            element_set_number=el.element_set_number,
            revolution_number=el.revolution_number,
        ),
        mean_orbit=MeanOrbitOut(
            period_min=orbit.period_min,
            semi_major_axis_km=orbit.semi_major_axis_km,
            perigee_altitude_km=orbit.perigee_altitude_km,
            apogee_altitude_km=orbit.apogee_altitude_km,
            deep_space=orbit.deep_space,
        ),
        provenance=Provenance(
            provider=es.provider,
            source_group=es.source_group,
            fetched_at=es.fetched_at,
            content_sha256=es.content_sha256,
        ),
        raw_omm=json.loads(es.raw_fields_json),
    )


@router.get("/satellites/{norad_id}/state", response_model=StateOut)
def get_state(
    norad_id: NoradId,
    session: SessionDep,
    clock: ClockDep,
    cache: CacheDep,
    time: OptionalTime = None,
) -> StateOut:
    entry = _entry_or_404(session, norad_id)
    when = time or clock()
    s = calc.state_at(cache.get(entry.elements), when)
    return StateOut(
        norad_id=norad_id,
        time=when,
        sgp4_status=_status_name(s.status),
        teme=_state_vector(s.position_teme_km, s.velocity_teme_km_s),
        itrf=_state_vector(s.position_itrf_km, s.velocity_itrf_km_s),
        geodetic=GeodeticOut(
            latitude_deg=s.geodetic.latitude_deg,
            longitude_deg=s.geodetic.longitude_deg,
            height_km=s.geodetic.height_km,
        )
        if s.geodetic
        else None,
        element_epoch=entry.elements.epoch,
        freshness=_freshness(entry.elements, when),
    )


@router.get("/satellites/{norad_id}/ground-track", response_model=GroundTrackOut)
def get_ground_track(
    norad_id: NoradId,
    session: SessionDep,
    clock: ClockDep,
    cache: CacheDep,
    settings: SettingsDep,
    start: OptionalTime = None,
    end: Annotated[
        AwareDatetime | None, Query(description="Default: start + one orbital period")
    ] = None,
    step_s: Annotated[float, Query(ge=1.0, le=3600.0)] = 30.0,
) -> GroundTrackOut:
    entry = _entry_or_404(session, norad_id)
    t0 = start or clock()
    t1 = end or t0 + timedelta(minutes=entry.elements.period_min)
    span = (t1 - t0).total_seconds()
    if span <= 0:
        raise HTTPException(status.HTTP_422_UNPROCESSABLE_CONTENT, "end must be after start")
    if span > settings.max_ground_track_span_s:
        raise HTTPException(
            status.HTTP_422_UNPROCESSABLE_CONTENT,
            f"span {span:.0f} s exceeds the limit of {settings.max_ground_track_span_s:.0f} s",
        )
    n_points = math.floor(span / step_s) + 2
    if n_points > settings.max_ground_track_points:
        raise HTTPException(
            status.HTTP_422_UNPROCESSABLE_CONTENT,
            f"{n_points} points requested; the limit is {settings.max_ground_track_points} "
            "(increase step_s or shorten the span)",
        )
    points, final_status = calc.ground_track(
        cache.get(entry.elements), t0, t1, timedelta(seconds=step_s)
    )
    return GroundTrackOut(
        norad_id=norad_id,
        start=t0,
        end=t1,
        step_s=step_s,
        sgp4_status=_status_name(final_status),
        points=[
            TrackPointOut(
                time=p.time,
                latitude_deg=p.point.latitude_deg,
                longitude_deg=p.point.longitude_deg,
                height_km=p.point.height_km,
            )
            for p in points
        ],
        element_epoch=entry.elements.epoch,
        freshness_at_start=_freshness(entry.elements, t0),
        freshness_at_end=_freshness(entry.elements, t1),
    )


@router.get("/satellites/{norad_id}/look-angles", response_model=LookAnglesOut)
def get_look_angles(
    norad_id: NoradId,
    session: SessionDep,
    clock: ClockDep,
    cache: CacheDep,
    lat: Annotated[float, Query(ge=-90.0, le=90.0, description="Observer geodetic latitude")],
    lon: Annotated[float, Query(ge=-180.0, le=180.0, description="Observer longitude, east +")],
    height_m: Annotated[float, Query(ge=-500.0, le=10_000.0)] = 0.0,
    time: OptionalTime = None,
) -> LookAnglesOut:
    entry = _entry_or_404(session, norad_id)
    when = time or clock()
    observer = engine.Observer(engine.Geodetic.from_degrees(lat, lon, height_m / 1000.0))
    la = calc.look_angles_at(cache.get(entry.elements), observer, when)
    return LookAnglesOut(
        norad_id=norad_id,
        time=when,
        observer=ObserverOut(latitude_deg=lat, longitude_deg=lon, height_m=height_m),
        sgp4_status=_status_name(la.status),
        azimuth_deg=la.azimuth_deg,
        elevation_deg=la.elevation_deg,
        range_km=la.range_km,
        range_rate_km_s=la.range_rate_km_s,
        above_horizon=None if la.elevation_deg is None else la.elevation_deg > 0.0,
        element_epoch=entry.elements.epoch,
        freshness=_freshness(entry.elements, when),
    )


@router.get(
    "/positions",
    response_model=PositionsOut,
    # Built and validated once here, then serialised directly. Letting FastAPI re-validate
    # the returned model against response_model doubled the cost for ~17 000 objects.
    response_class=Response,
    responses={200: {"content": {"application/json": {}}, "model": PositionsOut}},
)
def get_positions(
    session: SessionDep,
    clock: ClockDep,
    cache: CacheDep,
    time: OptionalTime = None,
    limit: Annotated[int, Query(ge=1, le=50_000)] = 50_000,
) -> Response:
    """Positions of every catalogued satellite at one instant (for the globe view).

    One engine call for the whole catalogue (checked SGP4 → TEME → ITRF → geodetic), on a
    cached catalogue snapshot that is rebuilt only when the catalogue changes.
    """
    when = time or clock()
    snap = cache.snapshot(session)
    out = calc.batch_positions(snap.batch, when)

    n = min(limit, len(snap.name))
    ok = out.status[:n] == 0
    failed = [
        FailedPosition(
            norad_id=int(snap.norad_id[i]), sgp4_status=_status_name(engine.Sgp4Status(int(code)))
        )
        for i, code in enumerate(out.status[:n])
        if code != 0
    ]
    xyz = out.position_itrf_km[:n][ok]
    body = PositionsOut(
        time=when,
        count=int(ok.sum()),
        norad_id=snap.norad_id[:n][ok].tolist(),
        name=[name for name, good in zip(snap.name[:n], ok, strict=True) if good],
        latitude_deg=np.degrees(out.latitude_rad[:n][ok]).tolist(),
        longitude_deg=np.degrees(out.longitude_rad[:n][ok]).tolist(),
        height_km=out.height_km[:n][ok].tolist(),
        x_itrf_km=xyz[:, 0].tolist(),
        y_itrf_km=xyz[:, 1].tolist(),
        z_itrf_km=xyz[:, 2].tolist(),
        freshness=classify_many(snap.epoch_unix_ns[:n][ok], snap.deep_space[:n][ok], when),
        failed=failed,
    )
    return Response(content=body.model_dump_json(), media_type="application/json")


@router.get("/catalog/status", response_model=CatalogStatus)
def get_catalog_status(session: SessionDep, clock: ClockDep, cache: CacheDep) -> CatalogStatus:
    now = clock()
    snap = cache.snapshot(session)
    counts: dict[Freshness, int] = {"current": 0, "aging": 0, "stale": 0}
    for label in classify_many(snap.epoch_unix_ns, snap.deep_space, now):
        counts[label] += 1
    return CatalogStatus(
        evaluated_at=now,
        satellites=len(snap.name),
        freshness_counts=counts,
        latest_fetches=[
            FetchOut(
                provider=f.provider,
                source_group=f.source_group,
                outcome=f.outcome,
                started_at=f.started_at,
                finished_at=f.finished_at,
                records_received=f.records_received,
                records_accepted=f.records_accepted,
                records_rejected=f.records_rejected,
                records_new=f.records_new,
                error_message=f.error_message,
            )
            for f in repo.latest_fetches(session)
        ],
    )
