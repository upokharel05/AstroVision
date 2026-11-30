"""Scheduler: wake-up timing, crash isolation and stopping."""

from __future__ import annotations

import asyncio
from dataclasses import dataclass
from datetime import timedelta

import anyio
import pytest
from astrovision_api.ingestion.provider import FetchedElements
from astrovision_api.ingestion.scheduler import (
    MIN_SLEEP_S,
    ingest_round,
    next_delay_s,
    run_scheduler,
)
from astrovision_api.ingestion.service import IngestionService, IngestReport
from astrovision_api.storage.db import init_db, make_engine, make_session_factory

from .conftest import FIXED_NOW, FakeClock, FixtureProvider

INTERVAL = 7200.0
BACKOFF = 900.0


def report(outcome: str, next_allowed_in_s: float | None = None) -> IngestReport:
    allowed = (
        None if next_allowed_in_s is None else FIXED_NOW + timedelta(seconds=next_allowed_in_s)
    )
    return IngestReport("celestrak", "g", outcome, next_allowed_at=allowed)  # type: ignore[arg-type]


def test_after_success_the_scheduler_sleeps_the_full_interval() -> None:
    assert next_delay_s([report("success")], FIXED_NOW, INTERVAL, BACKOFF) == INTERVAL


def test_an_error_wakes_it_after_the_backoff_even_if_other_groups_succeeded() -> None:
    reports = [report("success"), report("error")]
    assert next_delay_s(reports, FIXED_NOW, INTERVAL, BACKOFF) == BACKOFF


def test_a_skipped_group_wakes_it_just_after_its_next_allowed_time() -> None:
    reports = [report("success"), report("skipped", next_allowed_in_s=1800)]
    assert next_delay_s(reports, FIXED_NOW, INTERVAL, BACKOFF) == 1801


def test_the_delay_is_clamped_so_it_never_spins_or_oversleeps() -> None:
    almost_due = [report("skipped", next_allowed_in_s=0.5)]
    assert next_delay_s(almost_due, FIXED_NOW, INTERVAL, BACKOFF) == MIN_SLEEP_S
    far = [report("skipped", next_allowed_in_s=10 * INTERVAL)]
    assert next_delay_s(far, FIXED_NOW, INTERVAL, BACKOFF) == INTERVAL
    assert next_delay_s([], FIXED_NOW, INTERVAL, BACKOFF) == INTERVAL


@dataclass
class CrashingProvider:
    """Raises something that is not a ProviderError (a bug, not a fetch failure)."""

    @property
    def name(self) -> str:
        return "celestrak"

    async def fetch_group(self, group: str) -> FetchedElements:
        raise RuntimeError(f"bug while fetching {group}")


def service_for(provider: object, clock: FakeClock) -> IngestionService:
    engine = make_engine("sqlite://")
    init_db(engine)
    return IngestionService(
        provider,  # type: ignore[arg-type]
        make_session_factory(engine),
        clock,
        INTERVAL,
        BACKOFF,
        86400.0,
    )


def test_a_crash_in_one_group_is_reported_and_the_next_group_still_runs() -> None:
    clock = FakeClock()
    crashing = service_for(CrashingProvider(), clock)
    reports = anyio.run(ingest_round, crashing, ["stations", "visual"])
    assert [r.outcome for r in reports] == ["error", "error"]
    assert "bug while fetching stations" in reports[0].message
    assert "bug while fetching visual" in reports[1].message


@pytest.mark.parametrize("stop_after_calls", [1, 2])
def test_scheduler_runs_rounds_and_stops_when_asked(stop_after_calls: int) -> None:
    clock = FakeClock()

    @dataclass
    class StoppingProvider(FixtureProvider):
        stop: asyncio.Event | None = None

        async def fetch_group(self, group: str) -> FetchedElements:
            result = await super().fetch_group(group)
            if self.calls >= stop_after_calls and self.stop is not None:
                self.stop.set()
            return result

    async def main() -> int:
        provider = StoppingProvider(clock, stop=asyncio.Event())
        assert provider.stop is not None
        service = service_for(provider, clock)
        # The stop takes effect before the next group and before sleeping, so the test never
        # waits for the 2 h interval.
        await asyncio.wait_for(
            run_scheduler(service, ["stations", "visual"], clock, INTERVAL, BACKOFF, provider.stop),
            timeout=30,
        )
        return provider.calls

    assert asyncio.run(main()) == stop_after_calls
