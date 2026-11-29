"""Queries over satellites, element sets and the fetch log."""

from __future__ import annotations

from dataclasses import dataclass
from typing import Literal

from sqlalchemy import ColumnElement, Select, func, or_, select
from sqlalchemy.orm import Session

from .models import ElementSet, FetchLog, Satellite


@dataclass(frozen=True, slots=True)
class CatalogEntry:
    satellite: Satellite
    elements: ElementSet  # the current (latest-epoch) element set


def last_fetch(session: Session, provider: str, group: str) -> FetchLog | None:
    """The most recent fetch attempt (any outcome) for a provider group."""
    stmt = (
        select(FetchLog)
        .where(FetchLog.provider == provider, FetchLog.source_group == group)
        .order_by(FetchLog.started_at.desc(), FetchLog.id.desc())
        .limit(1)
    )
    return session.scalars(stmt).first()


def _current_element_set_ids() -> Select[tuple[int]]:
    """IDs of the latest-epoch element set of each satellite (ties: most recently stored)."""
    ranked = select(
        ElementSet.id.label("id"),
        func.row_number()
        .over(
            partition_by=ElementSet.norad_id,
            order_by=(ElementSet.epoch_unix_ns.desc(), ElementSet.id.desc()),
        )
        .label("rank"),
    ).subquery()
    return select(ranked.c.id).where(ranked.c.rank == 1)


def _escape_like(text: str) -> str:
    return text.replace("\\", "\\\\").replace("%", "\\%").replace("_", "\\_")


CatalogSort = Literal["norad_id", "recently_fetched", "epoch_desc"]


def search_catalog(
    session: Session,
    query: str | None,
    limit: int,
    offset: int,
    sort: CatalogSort = "norad_id",
) -> tuple[int, list[CatalogEntry]]:
    """Satellites with their current element set, filtered by name, NORAD ID or designator.

    sort: by NORAD ID, by when the current element set was fetched (newest first; ties by
    epoch), or by element epoch (newest first).
    """
    stmt = (
        select(Satellite, ElementSet)
        .join(ElementSet, ElementSet.norad_id == Satellite.norad_id)
        .where(ElementSet.id.in_(_current_element_set_ids()))
    )
    if query:
        q = query.strip()
        conditions: list[ColumnElement[bool]] = [
            Satellite.object_name.ilike(f"%{_escape_like(q)}%", escape="\\"),
            Satellite.international_designator.ilike(f"{_escape_like(q)}%", escape="\\"),
        ]
        if q.isdigit():
            conditions.append(Satellite.norad_id == int(q))
        stmt = stmt.where(or_(*conditions))

    total = session.scalar(select(func.count()).select_from(stmt.subquery())) or 0
    order = {
        "norad_id": (Satellite.norad_id,),
        "recently_fetched": (
            ElementSet.fetched_at.desc(),
            ElementSet.epoch_unix_ns.desc(),
            Satellite.norad_id,
        ),
        "epoch_desc": (ElementSet.epoch_unix_ns.desc(), Satellite.norad_id),
    }[sort]
    rows = session.execute(stmt.order_by(*order).limit(limit).offset(offset)).all()
    return total, [CatalogEntry(sat, es) for sat, es in rows]


def current_entry(session: Session, norad_id: int) -> CatalogEntry | None:
    stmt = (
        select(Satellite, ElementSet)
        .join(ElementSet, ElementSet.norad_id == Satellite.norad_id)
        .where(Satellite.norad_id == norad_id)
        .order_by(ElementSet.epoch_unix_ns.desc(), ElementSet.id.desc())
        .limit(1)
    )
    row = session.execute(stmt).first()
    return CatalogEntry(row[0], row[1]) if row else None


@dataclass(frozen=True, slots=True)
class CatalogRow:
    """Lightweight current-catalogue row (no raw OMM text) for bulk views."""

    norad_id: int
    name: str
    element_set_id: int
    epoch_unix_ns: int
    deep_space: bool


def catalog_version(session: Session) -> tuple[int, int, str]:
    """Changes whenever the current catalogue can have changed.

    Element sets are append-only, so (max id, count) changes exactly when one is added.
    max(updated_at) covers metadata changes (e.g. a renamed object).
    """
    max_id, count = session.execute(
        select(func.max(ElementSet.id), func.count(ElementSet.id))
    ).one()
    updated = session.scalar(select(func.max(Satellite.updated_at)))
    return (max_id or 0, count or 0, updated.isoformat() if updated else "")


def current_catalog_rows(session: Session) -> list[CatalogRow]:
    stmt = (
        select(
            Satellite.norad_id,
            Satellite.object_name,
            ElementSet.id,
            ElementSet.epoch_unix_ns,
            ElementSet.deep_space,
        )
        .join(ElementSet, ElementSet.norad_id == Satellite.norad_id)
        .where(ElementSet.id.in_(_current_element_set_ids()))
        .order_by(Satellite.norad_id)
    )
    return [CatalogRow(*row) for row in session.execute(stmt).all()]


def raw_fields_by_id(session: Session, ids: list[int]) -> dict[int, str]:
    """Stored OMM text for the given element-set IDs (chunked for SQLite's parameter limit)."""
    out: dict[int, str] = {}
    for start in range(0, len(ids), 5000):
        chunk = ids[start : start + 5000]
        rows = session.execute(
            select(ElementSet.id, ElementSet.raw_fields_json).where(ElementSet.id.in_(chunk))
        )
        out.update({row_id: raw for row_id, raw in rows})
    return out


def latest_fetches(session: Session) -> list[FetchLog]:
    """The most recent fetch attempt for every (provider, group)."""
    ranked = select(
        FetchLog.id.label("id"),
        func.row_number()
        .over(
            partition_by=(FetchLog.provider, FetchLog.source_group),
            order_by=(FetchLog.started_at.desc(), FetchLog.id.desc()),
        )
        .label("rank"),
    ).subquery()
    stmt = (
        select(FetchLog)
        .where(FetchLog.id.in_(select(ranked.c.id).where(ranked.c.rank == 1)))
        .order_by(FetchLog.provider, FetchLog.source_group)
    )
    return list(session.scalars(stmt))
