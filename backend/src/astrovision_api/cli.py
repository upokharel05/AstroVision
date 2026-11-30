"""Command-line entry point.

uv run astrovision ingest stations visual      # fetch groups now (rate limits apply)
uv run astrovision schedule                    # ingest ASTROVISION_INGEST_GROUPS forever
uv run astrovision import active.json --group active   # load a local OMM JSON file
uv run astrovision status                      # catalogue size and last fetches
uv run astrovision backup backup.sqlite3       # consistent online copy of the database
"""

from __future__ import annotations

import argparse
import asyncio
import contextlib
import json
import signal
import sqlite3
import sys
from collections.abc import Sequence
from dataclasses import asdict
from pathlib import Path

from sqlalchemy import Engine
from sqlalchemy.engine import make_url

from .clock import system_clock
from .config import Settings
from .ingestion.celestrak import CelestrakProvider
from .ingestion.file_provider import FileProvider
from .ingestion.provider import ElementProvider
from .ingestion.scheduler import run_scheduler
from .ingestion.service import IngestionService, IngestReport
from .log_config import configure_logging
from .main import make_http_client
from .storage import repository as repo
from .storage.db import init_db, make_engine, make_session_factory


def _service(
    settings: Settings, engine: Engine, provider: ElementProvider, rate_limited: bool = True
) -> IngestionService:
    return IngestionService(
        provider,
        make_session_factory(engine),
        system_clock,
        # A local file has no server to protect, so imports are not rate limited.
        settings.ingest_min_interval_s if rate_limited else 0.0,
        settings.ingest_error_backoff_s if rate_limited else 0.0,
        settings.max_future_epoch_s,
    )


def _print_reports(reports: Sequence[IngestReport]) -> int:
    for report in reports:
        print(json.dumps(asdict(report), default=str, indent=2))
    return 1 if any(r.outcome == "error" for r in reports) else 0


async def _ingest(settings: Settings, groups: list[str]) -> int:
    engine = make_engine(settings.database_url)
    init_db(engine)
    try:
        async with make_http_client(settings) as client:
            provider = CelestrakProvider(
                client, settings.celestrak_base_url, settings.max_response_bytes
            )
            service = _service(settings, engine, provider)
            return _print_reports([await service.ingest_group(g) for g in groups])
    finally:
        engine.dispose()


async def _import(settings: Settings, path: Path, group: str) -> int:
    engine = make_engine(settings.database_url)
    init_db(engine)
    try:
        provider = FileProvider(path, settings.max_response_bytes)
        service = _service(settings, engine, provider, rate_limited=False)
        return _print_reports([await service.ingest_group(group)])
    finally:
        engine.dispose()


async def _schedule(settings: Settings, groups: list[str]) -> int:
    """Run until SIGTERM/SIGINT. The fetch in progress, if any, finishes first."""
    stop = asyncio.Event()
    loop = asyncio.get_running_loop()
    for sig in (signal.SIGTERM, signal.SIGINT):
        # Not available on Windows' event loop; there Ctrl+C raises KeyboardInterrupt instead.
        with contextlib.suppress(NotImplementedError):
            loop.add_signal_handler(sig, stop.set)
    engine = make_engine(settings.database_url)
    init_db(engine)
    try:
        async with make_http_client(settings) as client:
            provider = CelestrakProvider(
                client, settings.celestrak_base_url, settings.max_response_bytes
            )
            await run_scheduler(
                _service(settings, engine, provider),
                groups,
                system_clock,
                settings.ingest_min_interval_s,
                settings.ingest_error_backoff_s,
                stop,
            )
    finally:
        engine.dispose()
    return 0


def _status(settings: Settings) -> int:
    engine = make_engine(settings.database_url)
    init_db(engine)
    with make_session_factory(engine)() as session:
        rows = repo.current_catalog_rows(session)
        print(f"satellites with elements: {len(rows)}")
        for f in repo.latest_fetches(session):
            print(
                f"{f.provider}/{f.source_group}: {f.outcome} at {f.started_at.isoformat()} "
                f"({f.records_accepted}/{f.records_received} accepted, {f.records_new} new)"
                + (f" error={f.error_message}" if f.error_message else "")
            )
    engine.dispose()
    return 0


def sqlite_path(database_url: str) -> Path:
    """The file behind a SQLite URL; anything else (or an in-memory database) is refused."""
    url = make_url(database_url)
    if url.get_backend_name() != "sqlite" or not url.database or url.database == ":memory:":
        raise ValueError(f"backup supports SQLite database files only, not {database_url!r}")
    return Path(url.database)


def backup_database(database_url: str, destination: Path) -> int:
    """Copy the live database with SQLite's online backup API, then verify the copy.

    Copying the file itself is unsafe while the API or the ingester is writing (WAL mode keeps
    recent commits in a separate -wal file). The backup API produces a consistent snapshot.
    It is written to a temporary name and renamed only once its integrity check passes.
    Returns the number of element sets in the copy.
    """
    source_path = sqlite_path(database_url)
    if not source_path.is_file():
        raise FileNotFoundError(f"database {source_path} does not exist")
    if destination.exists():
        raise FileExistsError(f"{destination} already exists; refusing to overwrite it")
    partial = destination.with_name(destination.name + ".partial")
    partial.unlink(missing_ok=True)
    with (
        contextlib.closing(sqlite3.connect(source_path)) as src,
        contextlib.closing(sqlite3.connect(partial)) as dst,
    ):
        src.backup(dst)
        (check,) = dst.execute("PRAGMA integrity_check").fetchone()
        (count,) = dst.execute("SELECT count(*) FROM element_sets").fetchone()
    if check != "ok":
        partial.unlink()
        raise RuntimeError(f"backup failed its integrity check: {check}")
    partial.rename(destination)
    return int(count)


def _backup(settings: Settings, destination: Path) -> int:
    try:
        count = backup_database(settings.database_url, destination)
    except (ValueError, OSError, RuntimeError, sqlite3.Error) as exc:
        print(f"backup failed: {exc}", file=sys.stderr)
        return 1
    print(f"backup written to {destination} ({count} element sets, integrity ok)")
    return 0


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(prog="astrovision")
    sub = parser.add_subparsers(dest="command", required=True)
    ingest = sub.add_parser("ingest", help="fetch CelesTrak GP groups now")
    ingest.add_argument("groups", nargs="*", help="groups (default: ASTROVISION_INGEST_GROUPS)")
    schedule = sub.add_parser("schedule", help="ingest groups periodically until stopped")
    schedule.add_argument("groups", nargs="*", help="groups (default: ASTROVISION_INGEST_GROUPS)")
    imp = sub.add_parser("import", help="load a local OMM JSON file (CelesTrak FORMAT=json)")
    imp.add_argument("file", type=Path)
    imp.add_argument("--group", required=True, help="name recorded in provenance")
    sub.add_parser("status", help="show catalogue status")
    backup = sub.add_parser("backup", help="write a consistent copy of the SQLite database")
    backup.add_argument("destination", type=Path)
    args = parser.parse_args(argv)

    settings = Settings()
    configure_logging(settings)
    match args.command:
        case "ingest":
            return asyncio.run(_ingest(settings, args.groups or settings.ingest_groups))
        case "schedule":
            return asyncio.run(_schedule(settings, args.groups or settings.ingest_groups))
        case "import":
            return asyncio.run(_import(settings, args.file, args.group))
        case "backup":
            return _backup(settings, args.destination)
        case _:
            return _status(settings)


if __name__ == "__main__":
    sys.exit(main())
