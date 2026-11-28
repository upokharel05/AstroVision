"""Interface for sources of orbital elements.

Concrete providers (CelesTrak first, Phase 3) implement :class:`ElementProvider`. A provider
only *retrieves* data and records where it came from. Parsing and validation happen
downstream, so every provider's output is checked by the same rules, and malformed records
are rejected with a reason instead of being silently repaired.
"""

from __future__ import annotations

from dataclasses import dataclass
from datetime import datetime
from typing import Literal, Protocol

ElementFormat = Literal["omm-json", "tle"]


class ProviderError(Exception):
    """The provider could not deliver data (network failure, HTTP error, rate limit)."""


@dataclass(frozen=True, slots=True)
class FetchedElements:
    """Raw payload from one provider request, with provenance.

    Attributes:
        provider: Stable provider identifier, e.g. ``"celestrak"``.
        group: Provider-specific group or query, e.g. ``"stations"``.
        fetched_at: When the payload was retrieved (timezone-aware UTC).
        format: Encoding of ``content``.
        content: The raw response body, stored unmodified for audit and re-parsing.
    """

    provider: str
    group: str
    fetched_at: datetime
    format: ElementFormat
    content: bytes


class ElementProvider(Protocol):
    """A source of GP orbital elements."""

    @property
    def name(self) -> str:
        """Stable provider identifier used in provenance records."""
        ...

    async def fetch_group(self, group: str) -> FetchedElements:
        """Retrieve the current element sets for ``group``.

        Implementations must respect the provider's usage policy (rate limits, caching).

        Raises:
            ProviderError: if the data could not be retrieved.
        """
        ...
