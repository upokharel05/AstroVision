"""Periodic ingestion: the loop behind ``astrovision schedule`` and the in-process scheduler.

The rate limit itself lives in IngestionService (read from the fetch log), so this loop only
decides *when to wake up*. It sleeps until the earliest moment any group may be fetched
again: 2 h after a success, the error backoff (15 min) after a failure, or the exact
``next_allowed_at`` of a skipped group. A wake-up that is a little early is harmless (the
service skips the group), so the delay is clamped to [MIN_SLEEP_S, min_interval].

Run exactly one scheduler per database. Two schedulers could both read "not fetched
recently" before either records its fetch and so fetch the same group twice.
"""

from __future__ import annotations

import asyncio
import contextlib
from collections.abc import Sequence
from datetime import datetime, timedelta

import structlog

from ..clock import Clock
from .service import IngestionService, IngestReport

log = structlog.get_logger("astrovision.scheduler")

MIN_SLEEP_S = 60.0
# Wake slightly after next_allowed_at so the service's `now < next_allowed` check has passed.
_SKIP_MARGIN = timedelta(seconds=1)


def next_delay_s(
    reports: Sequence[IngestReport],
    now: datetime,
    min_interval_s: float,
    error_backoff_s: float,
) -> float:
    """Seconds until the earliest group may be fetched again, clamped to [60 s, interval]."""
    wake_times: list[datetime] = []
    for r in reports:
        if r.outcome == "skipped" and r.next_allowed_at is not None:
            wake_times.append(r.next_allowed_at + _SKIP_MARGIN)
        elif r.outcome == "error":
            wake_times.append(now + timedelta(seconds=error_backoff_s))
        else:
            wake_times.append(now + timedelta(seconds=min_interval_s))
    if not wake_times:
        return min_interval_s
    delay = (min(wake_times) - now).total_seconds()
    return min(max(delay, MIN_SLEEP_S), min_interval_s)


async def ingest_round(
    service: IngestionService, groups: Sequence[str], stop: asyncio.Event | None = None
) -> list[IngestReport]:
    """Ingest each group once, unless ``stop`` is set (checked before each group).

    An unexpected exception is logged and reported as an error, and the next group still runs.
    """
    reports: list[IngestReport] = []
    for group in groups:
        if stop is not None and stop.is_set():
            break
        try:
            report = await service.ingest_group(group)
        except Exception as exc:  # one failure must never kill the scheduler
            log.exception("scheduled_ingest_crashed", group=group)
            report = IngestReport(service.provider_name, group, "error", message=repr(exc))
        log.info(
            "scheduled_ingest",
            group=group,
            outcome=report.outcome,
            accepted=report.accepted,
            new=report.new,
            rejected=report.rejected_count,
            message=report.message,
        )
        reports.append(report)
    return reports


async def run_scheduler(
    service: IngestionService,
    groups: Sequence[str],
    clock: Clock,
    min_interval_s: float,
    error_backoff_s: float,
    stop: asyncio.Event | None = None,
) -> None:
    """Ingest the groups, sleep until one is due, repeat, until ``stop`` is set.

    A stop request is honoured between groups and during the sleep. A fetch in progress is
    allowed to finish, so the database never sees a half-finished ingest (it is a single
    transaction anyway).
    """
    stop = stop or asyncio.Event()
    log.info("scheduler_started", groups=list(groups))
    while not stop.is_set():
        reports = await ingest_round(service, groups, stop)
        delay = next_delay_s(reports, clock(), min_interval_s, error_backoff_s)
        log.info("scheduler_sleeping", seconds=round(delay, 1))
        with contextlib.suppress(TimeoutError):
            await asyncio.wait_for(stop.wait(), timeout=delay)
    log.info("scheduler_stopped")
