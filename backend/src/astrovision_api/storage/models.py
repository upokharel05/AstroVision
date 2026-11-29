"""Database schema.

Element sets are stored as the **raw OMM record** (CCSDS keyword → original value text,
canonical JSON) together with provenance. The engine re-parses that text whenever the set is
used, so there is exactly one parser, and an audit can always see what was received. Columns
such as epoch and period are indexed copies, computed by the engine at ingestion time, for
querying only.
"""

from __future__ import annotations

from datetime import UTC, datetime

from sqlalchemy import (
    BigInteger,
    Boolean,
    DateTime,
    Float,
    ForeignKey,
    Index,
    Integer,
    String,
    Text,
    UniqueConstraint,
)
from sqlalchemy.engine import Dialect
from sqlalchemy.orm import DeclarativeBase, Mapped, mapped_column, relationship
from sqlalchemy.types import TypeDecorator


class UtcDateTime(TypeDecorator[datetime]):
    """Timezone-aware UTC datetimes on every backend.

    SQLite has no timezone support, and SQLAlchemy's DateTime(timezone=True) would hand back
    naive values from it. This type stores naive UTC and always returns aware UTC, and it
    refuses naive input so that ambiguity cannot enter the database.
    """

    impl = DateTime
    cache_ok = True

    def process_bind_param(self, value: datetime | None, dialect: Dialect) -> datetime | None:
        if value is None:
            return None
        if value.tzinfo is None or value.utcoffset() is None:
            raise ValueError("naive datetime cannot be stored; use timezone-aware UTC")
        return value.astimezone(UTC).replace(tzinfo=None)

    def process_result_value(self, value: datetime | None, dialect: Dialect) -> datetime | None:
        return None if value is None else value.replace(tzinfo=UTC)


class Base(DeclarativeBase):
    pass


class Satellite(Base):
    __tablename__ = "satellites"

    norad_id: Mapped[int] = mapped_column(BigInteger, primary_key=True, autoincrement=False)
    object_name: Mapped[str] = mapped_column(String(128), default="")
    international_designator: Mapped[str] = mapped_column(String(16), default="", index=True)
    first_seen_at: Mapped[datetime] = mapped_column(UtcDateTime)
    updated_at: Mapped[datetime] = mapped_column(UtcDateTime)

    element_sets: Mapped[list[ElementSet]] = relationship(back_populates="satellite")

    __table_args__ = (Index("ix_satellites_object_name", "object_name"),)


class ElementSet(Base):
    __tablename__ = "element_sets"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    norad_id: Mapped[int] = mapped_column(ForeignKey("satellites.norad_id"), index=True)

    # Exact received data and its provenance.
    raw_fields_json: Mapped[str] = mapped_column(Text)
    content_sha256: Mapped[str] = mapped_column(String(64))
    provider: Mapped[str] = mapped_column(String(32))
    source_group: Mapped[str] = mapped_column(String(64))
    fetched_at: Mapped[datetime] = mapped_column(UtcDateTime)
    fetch_id: Mapped[int] = mapped_column(ForeignKey("fetch_log.id"))

    # Indexed copies for querying, computed by the engine at ingestion time.
    epoch: Mapped[datetime] = mapped_column(UtcDateTime, index=True)
    epoch_unix_ns: Mapped[int] = mapped_column(BigInteger)
    element_set_number: Mapped[int] = mapped_column(Integer)
    mean_motion_rev_per_day: Mapped[float] = mapped_column(Float)
    eccentricity: Mapped[float] = mapped_column(Float)
    inclination_deg: Mapped[float] = mapped_column(Float)
    period_min: Mapped[float] = mapped_column(Float)
    semi_major_axis_km: Mapped[float] = mapped_column(Float)
    perigee_altitude_km: Mapped[float] = mapped_column(Float)
    apogee_altitude_km: Mapped[float] = mapped_column(Float)
    deep_space: Mapped[bool] = mapped_column(Boolean)

    satellite: Mapped[Satellite] = relationship(back_populates="element_sets")

    __table_args__ = (
        # The same record re-fetched later is a duplicate, not a new element set.
        UniqueConstraint("norad_id", "content_sha256", name="uq_element_set_content"),
        Index("ix_element_sets_norad_epoch", "norad_id", "epoch_unix_ns"),
    )


class FetchLog(Base):
    """One row per provider request, successful or not. Also drives the rate limit."""

    __tablename__ = "fetch_log"

    id: Mapped[int] = mapped_column(Integer, primary_key=True)
    provider: Mapped[str] = mapped_column(String(32))
    source_group: Mapped[str] = mapped_column(String(64))
    started_at: Mapped[datetime] = mapped_column(UtcDateTime)
    finished_at: Mapped[datetime] = mapped_column(UtcDateTime)
    outcome: Mapped[str] = mapped_column(String(16))  # "success" | "error"
    error_message: Mapped[str] = mapped_column(Text, default="")
    payload_sha256: Mapped[str] = mapped_column(String(64), default="")
    records_received: Mapped[int] = mapped_column(Integer, default=0)
    records_accepted: Mapped[int] = mapped_column(Integer, default=0)
    records_rejected: Mapped[int] = mapped_column(Integer, default=0)
    records_new: Mapped[int] = mapped_column(Integer, default=0)

    __table_args__ = (
        Index("ix_fetch_log_provider_group", "provider", "source_group", "started_at"),
    )
