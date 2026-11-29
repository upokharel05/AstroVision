from __future__ import annotations

from collections.abc import Iterator
from dataclasses import dataclass, field
from datetime import UTC, datetime, timedelta
from pathlib import Path

import anyio
import pytest
from astrovision_api.config import Settings
from astrovision_api.ingestion.provider import FetchedElements, ProviderError
from astrovision_api.ingestion.service import IngestionService, IngestReport
from astrovision_api.main import create_app
from fastapi import FastAPI
from fastapi.testclient import TestClient

REPO_ROOT = Path(__file__).resolve().parents[2]
FIXTURE_JSON = REPO_ROOT / "engine" / "tests" / "data" / "celestrak" / "stations-2026-11-28.json"

# About 11 h after the fixture's ISS epoch (2026-11-28T00:58:03Z).
FIXED_NOW = datetime(2026, 11, 28, 12, 0, 0, tzinfo=UTC)


@dataclass
class FakeClock:
    now: datetime = FIXED_NOW

    def __call__(self) -> datetime:
        return self.now

    def advance(self, **kwargs: float) -> None:
        self.now += timedelta(**kwargs)


@dataclass
class FixtureProvider:
    """Serves a fixed payload (by default the committed CelesTrak fixture), or fails."""

    clock: FakeClock
    content: bytes = field(default_factory=FIXTURE_JSON.read_bytes)
    error: str | None = None
    calls: int = 0

    @property
    def name(self) -> str:
        return "celestrak"

    async def fetch_group(self, group: str) -> FetchedElements:
        self.calls += 1
        if self.error is not None:
            raise ProviderError(self.error)
        return FetchedElements("celestrak", group, self.clock(), "omm-json", self.content)


@pytest.fixture
def settings() -> Settings:
    return Settings(environment="test", log_level="DEBUG", log_json=True, database_url="sqlite://")


@pytest.fixture
def clock() -> FakeClock:
    return FakeClock()


@pytest.fixture
def provider(clock: FakeClock) -> FixtureProvider:
    return FixtureProvider(clock)


@pytest.fixture
def app(settings: Settings, clock: FakeClock, provider: FixtureProvider) -> FastAPI:
    return create_app(settings, clock=clock, provider=provider)


@pytest.fixture
def client(app: FastAPI) -> Iterator[TestClient]:
    with TestClient(app) as c:
        yield c


def ingest(app: FastAPI, group: str = "stations") -> IngestReport:
    """Run the app's ingestion service (available once the lifespan has started)."""
    service: IngestionService = app.state.ingestion
    return anyio.run(service.ingest_group, group)


@pytest.fixture
def loaded_client(app: FastAPI, client: TestClient) -> TestClient:
    report = ingest(app)
    assert report.outcome == "success", report.message
    return client
