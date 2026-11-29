"""CelesTrak provider against a mocked transport (no network in tests)."""

from __future__ import annotations

from collections.abc import Callable

import anyio
import httpx2
import pytest
from astrovision_api.ingestion.celestrak import CelestrakProvider
from astrovision_api.ingestion.provider import FetchedElements, ProviderError

from .conftest import FIXTURE_JSON

BASE = "https://celestrak.org/NORAD/elements/gp.php"


def fetch(
    handler: Callable[[httpx2.Request], httpx2.Response],
    group: str = "stations",
    max_bytes: int = 10_000_000,
) -> FetchedElements:
    async def run() -> FetchedElements:
        async with httpx2.AsyncClient(
            transport=httpx2.MockTransport(handler), headers={"User-Agent": "test-agent"}
        ) as client:
            return await CelestrakProvider(client, BASE, max_bytes).fetch_group(group)

    return anyio.run(run)


def test_success_returns_payload_with_provenance() -> None:
    seen: list[httpx2.Request] = []

    def handler(request: httpx2.Request) -> httpx2.Response:
        seen.append(request)
        return httpx2.Response(200, content=FIXTURE_JSON.read_bytes())

    result = fetch(handler)
    assert result.provider == "celestrak"
    assert result.group == "stations"
    assert result.format == "omm-json"
    assert result.content == FIXTURE_JSON.read_bytes()
    assert result.fetched_at.tzinfo is not None
    request = seen[0]
    assert request.url.params["GROUP"] == "stations"
    assert request.url.params["FORMAT"] == "json"
    assert request.headers["User-Agent"] == "test-agent"


@pytest.mark.parametrize("code", [403, 404, 500, 503])
def test_http_errors_raise_provider_error(code: int) -> None:
    with pytest.raises(ProviderError, match=f"HTTP {code}"):
        fetch(lambda _: httpx2.Response(code, content=b"nope"))


def test_plain_text_answer_for_unknown_group_is_an_error() -> None:
    with pytest.raises(ProviderError, match="did not return OMM JSON"):
        fetch(lambda _: httpx2.Response(200, content=b"No GP data found"))


def test_oversized_response_is_refused() -> None:
    big = b"[" + b" " * 2000 + b"]"
    with pytest.raises(ProviderError, match="exceeds 1000 bytes"):
        fetch(lambda _: httpx2.Response(200, content=big), max_bytes=1000)


def test_timeout_becomes_provider_error() -> None:
    def handler(request: httpx2.Request) -> httpx2.Response:
        raise httpx2.ReadTimeout("slow", request=request)

    with pytest.raises(ProviderError, match="timed out"):
        fetch(handler)


def test_connection_error_becomes_provider_error() -> None:
    def handler(request: httpx2.Request) -> httpx2.Response:
        raise httpx2.ConnectError("refused", request=request)

    with pytest.raises(ProviderError, match="request failed"):
        fetch(handler)


@pytest.mark.parametrize("group", ["", "Stations", "../etc", "a" * 40, "x&FORMAT=tle"])
def test_invalid_group_names_never_reach_the_network(group: str) -> None:
    def handler(_: httpx2.Request) -> httpx2.Response:
        raise AssertionError("must not be called")

    with pytest.raises(ProviderError, match="invalid CelesTrak group"):
        fetch(handler, group=group)
