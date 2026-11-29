"""Injectable clock, so freshness and "now" are deterministic in tests."""

from __future__ import annotations

from collections.abc import Callable
from datetime import UTC, datetime

Clock = Callable[[], datetime]
"""Returns the current time as a timezone-aware UTC datetime."""


def system_clock() -> datetime:
    return datetime.now(UTC)
