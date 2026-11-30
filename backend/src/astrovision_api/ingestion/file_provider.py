"""Element sets from a local OMM JSON file (``astrovision import``).

For offline or air-gapped deployments, restoring a known data set, and container smoke tests.
The file must be exactly what CelesTrak serves for ``FORMAT=json``: a JSON array of OMM
records. It then goes through the same engine validation as a live fetch. Provenance records
provider ``file`` and the group name the operator gives.
"""

from __future__ import annotations

from datetime import UTC, datetime
from pathlib import Path

from .provider import FetchedElements, ProviderError


class FileProvider:
    """Reads one OMM JSON file. The ``group`` argument only names the data in provenance."""

    def __init__(self, path: Path, max_bytes: int) -> None:
        self._path = path
        self._max_bytes = max_bytes

    @property
    def name(self) -> str:
        return "file"

    async def fetch_group(self, group: str) -> FetchedElements:
        fetched_at = datetime.now(UTC)
        try:
            size = self._path.stat().st_size
            if size > self._max_bytes:
                raise ProviderError(
                    f"{self._path} is {size} bytes, over the {self._max_bytes} limit"
                )
            content = self._path.read_bytes()
        except OSError as exc:
            raise ProviderError(f"cannot read {self._path}: {exc.strerror or exc}") from exc
        if not content.lstrip().startswith(b"["):
            raise ProviderError(f"{self._path} is not an OMM JSON array")
        return FetchedElements(self.name, group, fetched_at, "omm-json", content)
