"""FastAPI application factory.

Run locally with:  uv run uvicorn --factory astrovision_api.main:create_app --reload

There is deliberately no module-level ``app``: building one opens the database, and importing
this module (tests, the CLI) must not have that side effect.
"""

from __future__ import annotations

import asyncio
import contextlib
from collections.abc import AsyncIterator

import httpx2
import structlog
from fastapi import FastAPI
from fastapi.middleware.cors import CORSMiddleware

from . import __version__
from .api import health, satellites
from .clock import Clock, system_clock
from .config import Settings
from .ingestion.celestrak import CelestrakProvider
from .ingestion.provider import ElementProvider
from .ingestion.service import IngestionService
from .log_config import configure_logging
from .middleware import request_context_middleware
from .services.propagation import PropagatorCache
from .storage.db import init_db, make_engine, make_session_factory

API_PREFIX = "/api/v1"
log = structlog.get_logger("astrovision")


def make_http_client(settings: Settings) -> httpx2.AsyncClient:
    return httpx2.AsyncClient(
        timeout=settings.http_timeout_s,
        headers={"User-Agent": settings.celestrak_user_agent},
        follow_redirects=True,
    )


async def _scheduler(service: IngestionService, settings: Settings) -> None:
    """Periodically ingest the configured groups. The service enforces the rate limit."""
    while True:
        for group in settings.ingest_groups:
            try:
                report = await service.ingest_group(group)
                log.info(
                    "scheduled_ingest", group=group, outcome=report.outcome, message=report.message
                )
            except Exception:  # never let one failure kill the scheduler
                log.exception("scheduled_ingest_crashed", group=group)
        await asyncio.sleep(settings.ingest_min_interval_s)


def create_app(
    settings: Settings | None = None,
    clock: Clock | None = None,
    provider: ElementProvider | None = None,
) -> FastAPI:
    """Build an application instance. Tests inject settings, a clock and a provider."""
    settings = settings or Settings()
    clock = clock or system_clock
    configure_logging(settings)

    engine = make_engine(settings.database_url)
    init_db(engine)
    session_factory = make_session_factory(engine)

    @contextlib.asynccontextmanager
    async def lifespan(app: FastAPI) -> AsyncIterator[None]:
        http_client = make_http_client(settings)
        app.state.ingestion = IngestionService(
            provider
            or CelestrakProvider(
                http_client, settings.celestrak_base_url, settings.max_response_bytes
            ),
            session_factory,
            clock,
            settings.ingest_min_interval_s,
            settings.ingest_error_backoff_s,
            settings.max_future_epoch_s,
        )
        task = (
            asyncio.create_task(_scheduler(app.state.ingestion, settings))
            if settings.scheduler_enabled
            else None
        )
        try:
            yield
        finally:
            if task is not None:
                task.cancel()
                with contextlib.suppress(asyncio.CancelledError):
                    await task
            await http_client.aclose()
            engine.dispose()

    app = FastAPI(
        title="AstroVision API",
        version=__version__,
        description=(
            "Satellite positions calculated with SGP4 from public GP orbital elements. "
            "These are calculated states, not spacecraft telemetry."
        ),
        lifespan=lifespan,
    )
    app.state.settings = settings
    app.state.clock = clock
    app.state.session_factory = session_factory
    app.state.propagators = PropagatorCache()
    app.add_middleware(
        CORSMiddleware,
        allow_origins=settings.cors_origins,
        allow_methods=["GET"],
        allow_headers=["*"],
        expose_headers=["X-Request-ID"],
    )
    app.middleware("http")(request_context_middleware)
    app.include_router(health.router, prefix=API_PREFIX)
    app.include_router(satellites.router, prefix=API_PREFIX)

    log.info("app_created", environment=settings.environment, version=__version__)
    return app
