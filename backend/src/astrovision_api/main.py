"""FastAPI application factory and ASGI entry point.

Run locally with:  uv run uvicorn astrovision_api.main:app --reload
"""

from __future__ import annotations

import structlog
from fastapi import FastAPI
from fastapi.middleware.cors import CORSMiddleware

from . import __version__
from .api import health
from .config import Settings
from .log_config import configure_logging
from .middleware import request_context_middleware

API_PREFIX = "/api/v1"


def create_app(settings: Settings | None = None) -> FastAPI:
    """Build an application instance. Tests pass explicit settings."""
    settings = settings or Settings()
    configure_logging(settings)

    app = FastAPI(
        title="AstroVision API",
        version=__version__,
        description=(
            "Satellite positions calculated with SGP4 from public GP orbital elements. "
            "These are calculated states, not spacecraft telemetry."
        ),
    )
    app.state.settings = settings
    app.add_middleware(
        CORSMiddleware,
        allow_origins=settings.cors_origins,
        allow_methods=["GET"],
        allow_headers=["*"],
        expose_headers=["X-Request-ID"],
    )
    app.middleware("http")(request_context_middleware)
    app.include_router(health.router, prefix=API_PREFIX)

    structlog.get_logger("astrovision").info(
        "app_created", environment=settings.environment, version=__version__
    )
    return app


app = create_app()
