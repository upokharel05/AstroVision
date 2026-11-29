"""Command-line entry point.

uv run astrovision ingest stations visual      # fetch groups now (rate limits apply)
uv run astrovision status                      # catalogue size and last fetches
"""

from __future__ import annotations

import argparse
import asyncio
import json
import sys
from dataclasses import asdict

from .clock import system_clock
from .config import Settings
from .ingestion.celestrak import CelestrakProvider
from .ingestion.service import IngestionService
from .log_config import configure_logging
from .main import make_http_client
from .storage import repository as repo
from .storage.db import init_db, make_engine, make_session_factory


async def _ingest(settings: Settings, groups: list[str]) -> int:
    engine = make_engine(settings.database_url)
    init_db(engine)
    sessions = make_session_factory(engine)
    async with make_http_client(settings) as client:
        service = IngestionService(
            CelestrakProvider(client, settings.celestrak_base_url, settings.max_response_bytes),
            sessions,
            system_clock,
            settings.ingest_min_interval_s,
            settings.ingest_error_backoff_s,
            settings.max_future_epoch_s,
        )
        failures = 0
        for group in groups:
            report = await service.ingest_group(group)
            print(json.dumps(asdict(report), default=str, indent=2))
            failures += report.outcome == "error"
    engine.dispose()
    return 1 if failures else 0


def _status(settings: Settings) -> int:
    engine = make_engine(settings.database_url)
    init_db(engine)
    with make_session_factory(engine)() as session:
        entries = repo.all_current_entries(session, limit=1_000_000)
        print(f"satellites with elements: {len(entries)}")
        for f in repo.latest_fetches(session):
            print(
                f"{f.provider}/{f.source_group}: {f.outcome} at {f.started_at.isoformat()} "
                f"({f.records_accepted}/{f.records_received} accepted, {f.records_new} new)"
                + (f" error={f.error_message}" if f.error_message else "")
            )
    engine.dispose()
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="astrovision")
    sub = parser.add_subparsers(dest="command", required=True)
    ingest = sub.add_parser("ingest", help="fetch CelesTrak GP groups now")
    ingest.add_argument("groups", nargs="*", help="groups (default: ASTROVISION_INGEST_GROUPS)")
    sub.add_parser("status", help="show catalogue status")
    args = parser.parse_args(argv)

    settings = Settings()
    configure_logging(settings)
    if args.command == "ingest":
        return asyncio.run(_ingest(settings, args.groups or settings.ingest_groups))
    return _status(settings)


if __name__ == "__main__":
    sys.exit(main())
