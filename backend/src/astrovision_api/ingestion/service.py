"""Ingestion: fetch a provider group, validate every record with the engine, store it.

Rules:
  * Rate limit from the fetch log (survives restarts): a group is not re-fetched within
    `min_interval` of a successful fetch, or within `error_backoff` of a failed one.
  * Each record is parsed by the engine on its own. A rejected record is counted, logged with
    its reason, and never repaired. One bad record does not block the rest.
  * Element sets whose epoch is implausibly far after the fetch time are rejected.
  * Identical records seen again are duplicates, not new element sets (content hash).
  * Everything from one fetch is stored in a single transaction, with its provenance.
"""

from __future__ import annotations

import hashlib
import json
from dataclasses import dataclass, field
from datetime import datetime, timedelta
from typing import Literal

import anyio
import astrovision_engine as engine
import structlog
from sqlalchemy import select
from sqlalchemy.orm import Session, sessionmaker

from ..clock import Clock
from ..storage.models import ElementSet, FetchLog, Satellite
from ..storage.repository import last_fetch
from .omm_json import OmmDecodeError, OmmRecord, canonical_json, decode_omm_json
from .provider import ElementProvider, FetchedElements, ProviderError

log = structlog.get_logger("astrovision.ingestion")

MAX_REPORTED_REJECTIONS = 100


@dataclass(frozen=True, slots=True)
class RejectedRecord:
    index: int
    norad_id: str | None
    reason: str


@dataclass(slots=True)
class IngestReport:
    provider: str
    group: str
    outcome: Literal["success", "skipped", "error"]
    message: str = ""
    fetch_id: int | None = None
    received: int = 0
    accepted: int = 0
    new: int = 0
    duplicates: int = 0
    rejected: list[RejectedRecord] = field(default_factory=list)
    rejected_count: int = 0
    next_allowed_at: datetime | None = None


@dataclass(frozen=True, slots=True)
class _Accepted:
    norad_id: int
    object_name: str
    designator: str
    raw_json: str
    sha256: str
    elements: engine.MeanElements
    orbit: engine.MeanOrbit


class IngestionService:
    def __init__(
        self,
        provider: ElementProvider,
        session_factory: sessionmaker[Session],
        clock: Clock,
        min_interval_s: float,
        error_backoff_s: float,
        max_future_epoch_s: float,
    ) -> None:
        self._provider = provider
        self._sessions = session_factory
        self._clock = clock
        self._min_interval = timedelta(seconds=min_interval_s)
        self._error_backoff = timedelta(seconds=error_backoff_s)
        self._max_future_epoch = timedelta(seconds=max_future_epoch_s)

    @property
    def provider_name(self) -> str:
        return self._provider.name

    async def ingest_group(self, group: str) -> IngestReport:
        provider = self._provider.name
        now = self._clock()
        with self._sessions() as session:
            previous = last_fetch(session, provider, group)
        if previous is not None:
            wait = self._min_interval if previous.outcome == "success" else self._error_backoff
            next_allowed = previous.started_at + wait
            if now < next_allowed:
                log.info(
                    "ingest_skipped",
                    provider=provider,
                    group=group,
                    next_allowed_at=next_allowed.isoformat(),
                )
                return IngestReport(
                    provider,
                    group,
                    "skipped",
                    message=f"last {previous.outcome} fetch at {previous.started_at.isoformat()}; "
                    f"next allowed at {next_allowed.isoformat()}",
                    next_allowed_at=next_allowed,
                )

        try:
            fetched = await self._provider.fetch_group(group)
        except ProviderError as exc:
            fetch_id = self._record_failure(provider, group, now, str(exc))
            log.warning("ingest_fetch_failed", provider=provider, group=group, error=str(exc))
            return IngestReport(provider, group, "error", message=str(exc), fetch_id=fetch_id)

        return await anyio.to_thread.run_sync(self._store, fetched, now)

    # ---- internals ----------------------------------------------------------------------

    def _record_failure(self, provider: str, group: str, started: datetime, error: str) -> int:
        with self._sessions.begin() as session:
            entry = FetchLog(
                provider=provider,
                source_group=group,
                started_at=started,
                finished_at=self._clock(),
                outcome="error",
                error_message=error[:2000],
            )
            session.add(entry)
            session.flush()
            return entry.id

    def _validate(self, index: int, record: OmmRecord, fetched_at: datetime) -> _Accepted:
        el = engine.parse_omm(record)  # raises ParseError / InvalidElementsError
        orbit = engine.Sgp4Propagator(el).mean_orbit  # SGP4 must also accept it at epoch
        epoch = engine.julian_date_to_datetime(el.epoch)
        if epoch - fetched_at > self._max_future_epoch:
            raise engine.InvalidElementsError(
                f"epoch {epoch.isoformat()} is implausibly far after fetch time "
                f"{fetched_at.isoformat()}"
            )
        raw = canonical_json(record)
        return _Accepted(
            norad_id=el.catalog_number,
            object_name=record.get("OBJECT_NAME", "").strip()[:128],
            designator=el.international_designator,
            raw_json=raw,
            sha256=hashlib.sha256(raw.encode("utf-8")).hexdigest(),
            elements=el,
            orbit=orbit,
        )

    def _store(self, fetched: FetchedElements, started: datetime) -> IngestReport:
        report = IngestReport(fetched.provider, fetched.group, "success")
        payload_sha = hashlib.sha256(fetched.content).hexdigest()
        try:
            records = decode_omm_json(fetched.content)
        except OmmDecodeError as exc:
            report.outcome = "error"
            report.message = str(exc)
            report.fetch_id = self._record_failure(
                fetched.provider, fetched.group, started, f"decode: {exc}"
            )
            log.warning("ingest_decode_failed", group=fetched.group, error=str(exc))
            return report

        report.received = len(records)
        accepted: list[_Accepted] = []
        for index, record in enumerate(records):
            try:
                accepted.append(self._validate(index, record, fetched.fetched_at))
            except engine.AstroVisionError as exc:
                report.rejected_count += 1
                rejection = RejectedRecord(index, record.get("NORAD_CAT_ID"), str(exc))
                if len(report.rejected) < MAX_REPORTED_REJECTIONS:
                    report.rejected.append(rejection)
                log.warning(
                    "omm_record_rejected",
                    group=fetched.group,
                    index=index,
                    norad_id=rejection.norad_id,
                    reason=rejection.reason,
                )
        report.accepted = len(accepted)

        with self._sessions.begin() as session:
            entry = FetchLog(
                provider=fetched.provider,
                source_group=fetched.group,
                started_at=started,
                finished_at=self._clock(),
                outcome="success",
                payload_sha256=payload_sha,
                records_received=report.received,
                records_accepted=report.accepted,
                records_rejected=report.rejected_count,
            )
            session.add(entry)
            session.flush()
            report.fetch_id = entry.id
            # Prefetch in bulk so that no row-by-row round trips are needed (a full
            # catalogue is ~17 000 records), then flush once.
            norad_ids = sorted({item.norad_id for item in accepted})
            satellites = _satellites_by_id(session, norad_ids)
            known = _known_content(session, norad_ids)
            for item in accepted:
                if self._upsert(session, item, fetched, entry.id, satellites, known):
                    report.new += 1
                else:
                    report.duplicates += 1
            entry.records_new = report.new

        report.message = (
            f"{report.accepted}/{report.received} accepted, {report.new} new, "
            f"{report.duplicates} duplicates, {report.rejected_count} rejected"
        )
        log.info(
            "ingest_completed",
            provider=fetched.provider,
            group=fetched.group,
            received=report.received,
            accepted=report.accepted,
            new=report.new,
            duplicates=report.duplicates,
            rejected=report.rejected_count,
        )
        return report

    def _upsert(
        self,
        session: Session,
        item: _Accepted,
        fetched: FetchedElements,
        fetch_id: int,
        satellites: dict[int, Satellite],
        known: set[tuple[int, str]],
    ) -> bool:
        """Insert the element set unless already stored; returns True if new.

        `satellites` and `known` are the prefetched rows, kept up to date as records are
        added, so duplicates inside a single payload are caught too.
        """
        now = self._clock()
        satellite = satellites.get(item.norad_id)
        if satellite is None:
            satellite = Satellite(
                norad_id=item.norad_id,
                object_name=item.object_name,
                international_designator=item.designator,
                first_seen_at=now,
                updated_at=now,
            )
            session.add(satellite)
            satellites[item.norad_id] = satellite
        else:
            if item.object_name and satellite.object_name != item.object_name:
                satellite.object_name = item.object_name
            if item.designator and satellite.international_designator != item.designator:
                satellite.international_designator = item.designator
            satellite.updated_at = now

        if (item.norad_id, item.sha256) in known:
            return False
        known.add((item.norad_id, item.sha256))

        el, orbit = item.elements, item.orbit
        session.add(
            ElementSet(
                norad_id=item.norad_id,
                raw_fields_json=item.raw_json,
                content_sha256=item.sha256,
                provider=fetched.provider,
                source_group=fetched.group,
                fetched_at=fetched.fetched_at,
                fetch_id=fetch_id,
                epoch=engine.julian_date_to_datetime(el.epoch),
                epoch_unix_ns=engine.julian_date_to_unix_ns(el.epoch),
                element_set_number=el.element_set_number,
                mean_motion_rev_per_day=el.mean_motion_rev_per_day,
                eccentricity=el.eccentricity,
                inclination_deg=el.inclination_deg,
                period_min=orbit.period_min,
                semi_major_axis_km=orbit.semi_major_axis_km,
                perigee_altitude_km=orbit.perigee_altitude_km,
                apogee_altitude_km=orbit.apogee_altitude_km,
                deep_space=orbit.deep_space,
            )
        )
        return True


_CHUNK = 5000  # below SQLite's bound-parameter limit


def _satellites_by_id(session: Session, norad_ids: list[int]) -> dict[int, Satellite]:
    out: dict[int, Satellite] = {}
    for start in range(0, len(norad_ids), _CHUNK):
        chunk = norad_ids[start : start + _CHUNK]
        out.update(
            {
                s.norad_id: s
                for s in session.scalars(select(Satellite).where(Satellite.norad_id.in_(chunk)))
            }
        )
    return out


def _known_content(session: Session, norad_ids: list[int]) -> set[tuple[int, str]]:
    out: set[tuple[int, str]] = set()
    for start in range(0, len(norad_ids), _CHUNK):
        chunk = norad_ids[start : start + _CHUNK]
        rows = session.execute(
            select(ElementSet.norad_id, ElementSet.content_sha256).where(
                ElementSet.norad_id.in_(chunk)
            )
        )
        out.update((norad, sha) for norad, sha in rows)
    return out


def decode_stored_fields(raw_fields_json: str) -> OmmRecord:
    """The stored keyword → text record (for re-parsing with the engine)."""
    data = json.loads(raw_fields_json)
    if not isinstance(data, dict):
        raise ValueError("stored element set is not a JSON object")
    return {str(k): str(v) for k, v in data.items()}
