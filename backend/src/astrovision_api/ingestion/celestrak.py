"""CelesTrak GP data provider (OMM JSON).

API: https://celestrak.org/NORAD/documentation/gp-data-formats.php
    GET gp.php?GROUP=<group>&FORMAT=json

CelesTrak updates GP data about every 2 hours and blocks clients that poll more often. This
class performs a single request when asked. The rate limit is enforced by IngestionService
from the fetch log, so it survives restarts.
"""

from __future__ import annotations

import re
from datetime import UTC, datetime

import httpx2

from .provider import FetchedElements, ProviderError

# CelesTrak group names are short lower-case identifiers (e.g. "stations", "gps-ops").
_GROUP_PATTERN = re.compile(r"^[a-z0-9][a-z0-9-]{0,31}$")


class CelestrakProvider:
    """Fetches one GP group from CelesTrak as OMM JSON."""

    def __init__(
        self,
        client: httpx2.AsyncClient,
        base_url: str,
        max_response_bytes: int,
    ) -> None:
        self._client = client
        self._base_url = base_url
        self._max_bytes = max_response_bytes

    @property
    def name(self) -> str:
        return "celestrak"

    async def fetch_group(self, group: str) -> FetchedElements:
        if not _GROUP_PATTERN.fullmatch(group):
            raise ProviderError(f"invalid CelesTrak group name {group!r}")
        fetched_at = datetime.now(UTC)
        try:
            async with self._client.stream(
                "GET", self._base_url, params={"GROUP": group, "FORMAT": "json"}
            ) as response:
                if response.status_code != 200:
                    raise ProviderError(f"CelesTrak returned HTTP {response.status_code}")
                chunks: list[bytes] = []
                size = 0
                async for chunk in response.aiter_bytes():
                    size += len(chunk)
                    if size > self._max_bytes:
                        raise ProviderError(
                            f"CelesTrak response exceeds {self._max_bytes} bytes; refusing it"
                        )
                    chunks.append(chunk)
        except httpx2.TimeoutException as exc:
            raise ProviderError(f"CelesTrak request timed out: {exc}") from exc
        except httpx2.HTTPError as exc:
            raise ProviderError(f"CelesTrak request failed: {exc}") from exc

        content = b"".join(chunks)
        # For unknown groups CelesTrak answers 200 with a plain-text message, not JSON.
        if not content.lstrip().startswith(b"["):
            snippet = content[:120].decode("utf-8", errors="replace").strip()
            raise ProviderError(f"CelesTrak did not return OMM JSON: {snippet!r}")
        return FetchedElements(
            provider=self.name,
            group=group,
            fetched_at=fetched_at,
            format="omm-json",
            content=content,
        )
