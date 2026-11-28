"""Structured logging with structlog.

Both structlog loggers and stdlib loggers (uvicorn, libraries) go through the same processor
chain, so every line has the same shape: ISO-8601 UTC timestamp, level, logger, event, and any
bound context such as ``request_id``.
"""

from __future__ import annotations

import logging
import sys

import structlog
from structlog.typing import Processor

from .config import Settings


def configure_logging(settings: Settings) -> None:
    """Configure structlog and route the stdlib root logger through it."""
    shared: list[Processor] = [
        structlog.contextvars.merge_contextvars,
        structlog.stdlib.add_log_level,
        structlog.stdlib.add_logger_name,
        structlog.processors.TimeStamper(fmt="iso", utc=True),
        structlog.processors.StackInfoRenderer(),
    ]
    renderer: Processor = (
        structlog.processors.JSONRenderer()
        if settings.log_json
        else structlog.dev.ConsoleRenderer(colors=sys.stderr.isatty())
    )

    structlog.configure(
        processors=[*shared, structlog.stdlib.ProcessorFormatter.wrap_for_formatter],
        logger_factory=structlog.stdlib.LoggerFactory(),
        wrapper_class=structlog.stdlib.BoundLogger,
        cache_logger_on_first_use=True,
    )

    handler = logging.StreamHandler()
    handler.setFormatter(
        structlog.stdlib.ProcessorFormatter(
            foreign_pre_chain=shared,
            processors=[
                structlog.stdlib.ProcessorFormatter.remove_processors_meta,
                structlog.processors.format_exc_info,
                renderer,
            ],
        )
    )
    root = logging.getLogger()
    root.handlers = [handler]
    root.setLevel(settings.log_level)

    # Our middleware logs each request, so uvicorn's access log would be a duplicate.
    for name in ("uvicorn", "uvicorn.error"):
        logging.getLogger(name).handlers = []
        logging.getLogger(name).propagate = True
    logging.getLogger("uvicorn.access").handlers = []
    logging.getLogger("uvicorn.access").propagate = False
    # asyncio logs its event-loop selection at DEBUG; it is noise for this service.
    logging.getLogger("asyncio").setLevel(logging.WARNING)
