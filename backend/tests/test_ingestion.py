"""Ingestion service: validation, provenance, deduplication and rate limiting."""

from __future__ import annotations

import hashlib
import json

import pytest
from astrovision_api.ingestion.omm_json import canonical_json, decode_omm_json
from astrovision_api.storage.models import ElementSet, FetchLog, Satellite
from fastapi import FastAPI
from sqlalchemy import func, select
from sqlalchemy.orm import Session, sessionmaker

from .conftest import FIXTURE_JSON, FakeClock, FixtureProvider, ingest


def sessions(app: FastAPI) -> sessionmaker[Session]:
    factory: sessionmaker[Session] = app.state.session_factory
    return factory


def count(app: FastAPI, model: type) -> int:
    with sessions(app)() as s:
        return s.scalar(select(func.count()).select_from(model)) or 0


def payload_with(records: list[dict[str, str]]) -> bytes:
    return json.dumps(records).encode()


@pytest.mark.usefixtures("client")
def test_fixture_ingests_completely_with_provenance(app: FastAPI, clock: FakeClock) -> None:
    report = ingest(app)
    assert report.outcome == "success"
    assert (report.received, report.accepted, report.new, report.rejected_count) == (18, 18, 18, 0)
    assert count(app, Satellite) == 18
    assert count(app, ElementSet) == 18

    with sessions(app)() as s:
        iss = s.scalars(select(ElementSet).where(ElementSet.norad_id == 25544)).one()
        original = next(
            r for r in decode_omm_json(FIXTURE_JSON.read_bytes()) if r["NORAD_CAT_ID"] == "25544"
        )
        # The exact received text is stored, with its hash.
        assert iss.raw_fields_json == canonical_json(original)
        assert iss.content_sha256 == hashlib.sha256(iss.raw_fields_json.encode()).hexdigest()
        assert (iss.provider, iss.source_group, iss.fetched_at) == (
            "celestrak",
            "stations",
            clock(),
        )
        assert iss.epoch.isoformat() == "2026-11-28T00:58:03.424224+00:00"
        assert iss.deep_space is False
        assert 92.9 < iss.period_min < 93.0
        sat = s.get(Satellite, 25544)
        assert sat is not None
        assert (sat.object_name, sat.international_designator) == ("ISS (ZARYA)", "1998-067A")
        log = s.scalars(select(FetchLog)).one()
        assert log.outcome == "success"
        assert log.payload_sha256 == hashlib.sha256(FIXTURE_JSON.read_bytes()).hexdigest()


@pytest.mark.usefixtures("client")
def test_rate_limit_after_success(
    app: FastAPI, clock: FakeClock, provider: FixtureProvider
) -> None:
    assert ingest(app).outcome == "success"
    clock.advance(hours=1, minutes=59)
    skipped = ingest(app)
    assert skipped.outcome == "skipped"
    assert skipped.next_allowed_at is not None
    assert provider.calls == 1  # the provider was not contacted

    clock.advance(minutes=1)
    again = ingest(app)
    assert again.outcome == "success"
    assert provider.calls == 2
    # Same content: duplicates, not new element sets.
    assert (again.new, again.duplicates) == (0, 18)
    assert count(app, ElementSet) == 18


@pytest.mark.usefixtures("client")
def test_failed_fetch_is_logged_and_backs_off(
    app: FastAPI, clock: FakeClock, provider: FixtureProvider
) -> None:
    provider.error = "CelesTrak returned HTTP 503"
    failed = ingest(app)
    assert failed.outcome == "error"
    assert "503" in failed.message
    with sessions(app)() as s:
        log = s.scalars(select(FetchLog)).one()
        assert (log.outcome, log.error_message) == ("error", "CelesTrak returned HTTP 503")

    clock.advance(minutes=14)
    assert ingest(app).outcome == "skipped"  # no hammering after an error
    provider.error = None
    clock.advance(minutes=1)
    assert ingest(app).outcome == "success"
    assert provider.calls == 2


@pytest.mark.usefixtures("client")
def test_bad_records_are_rejected_individually_with_reasons(
    app: FastAPI, provider: FixtureProvider
) -> None:
    records = decode_omm_json(FIXTURE_JSON.read_bytes())
    good = records[0]
    bad = [
        {**good, "NORAD_CAT_ID": "90001", "MEAN_MOTION": "abc"},
        {**good, "NORAD_CAT_ID": "90002", "ECCENTRICITY": "1.5"},
        {**good, "NORAD_CAT_ID": "90003", "EPHEMERIS_TYPE": "4"},  # SGP4-XP
        {**good, "NORAD_CAT_ID": "90004", "EPOCH": "2026-12-25T00:00:00"},  # far future
        {k: v for k, v in good.items() if k != "EPOCH"} | {"NORAD_CAT_ID": "90005"},
    ]
    provider.content = payload_with([*records, *bad])
    report = ingest(app)
    assert report.outcome == "success"
    assert (report.received, report.accepted, report.rejected_count) == (23, 18, 5)
    reasons = {r.norad_id: r.reason for r in report.rejected}
    assert "invalid number" in reasons["90001"]
    assert "eccentricity" in reasons["90002"]
    assert "SGP4-XP" in reasons["90003"]
    assert "implausibly far after fetch time" in reasons["90004"]
    assert "EPOCH is missing" in reasons["90005"]
    assert count(app, ElementSet) == 18  # nothing from the rejected records was stored
    with sessions(app)() as s:
        assert s.get(Satellite, 90001) is None


@pytest.mark.usefixtures("client")
def test_duplicate_within_one_payload_is_stored_once(
    app: FastAPI, provider: FixtureProvider
) -> None:
    records = decode_omm_json(FIXTURE_JSON.read_bytes())
    provider.content = payload_with([records[0], records[1], records[0]])
    report = ingest(app)
    assert (report.received, report.accepted, report.new, report.duplicates) == (3, 3, 2, 1)
    assert count(app, ElementSet) == 2


@pytest.mark.usefixtures("client")
def test_undecodable_payload_is_a_logged_error(app: FastAPI, provider: FixtureProvider) -> None:
    provider.content = b'{"not": "an array"}'
    report = ingest(app)
    assert report.outcome == "error"
    assert "array" in report.message
    with sessions(app)() as s:
        assert s.scalars(select(FetchLog)).one().outcome == "error"
    assert count(app, ElementSet) == 0


@pytest.mark.usefixtures("client")
def test_newer_element_set_becomes_current_and_history_is_kept(
    app: FastAPI, clock: FakeClock, provider: FixtureProvider
) -> None:
    assert ingest(app).outcome == "success"
    records = decode_omm_json(FIXTURE_JSON.read_bytes())
    iss = next(r for r in records if r["NORAD_CAT_ID"] == "25544")
    newer = {**iss, "EPOCH": "2026-11-28T10:00:00.000000", "ELEMENT_SET_NO": "1000"}
    provider.content = payload_with([newer])
    clock.advance(hours=2)
    report = ingest(app)
    assert (report.new, report.duplicates) == (1, 0)
    with sessions(app)() as s:
        epochs = s.scalars(
            select(ElementSet.epoch).where(ElementSet.norad_id == 25544).order_by(ElementSet.epoch)
        ).all()
        assert [e.isoformat() for e in epochs] == [
            "2026-11-28T00:58:03.424224+00:00",
            "2026-11-28T10:00:00+00:00",
        ]
