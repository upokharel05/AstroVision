from __future__ import annotations

import logging
import re

import pytest
from fastapi.testclient import TestClient


def test_generates_request_id_when_absent(client: TestClient) -> None:
    response = client.get("/api/v1/health")
    assert re.fullmatch(r"[0-9a-f]{32}", response.headers["X-Request-ID"])


def test_echoes_valid_incoming_request_id(client: TestClient) -> None:
    response = client.get("/api/v1/health", headers={"X-Request-ID": "trace-abc-123"})
    assert response.headers["X-Request-ID"] == "trace-abc-123"


def test_replaces_oversized_incoming_request_id(client: TestClient) -> None:
    response = client.get("/api/v1/health", headers={"X-Request-ID": "x" * 500})
    assert response.headers["X-Request-ID"] != "x" * 500
    assert re.fullmatch(r"[0-9a-f]{32}", response.headers["X-Request-ID"])


def test_request_is_logged_with_bound_request_id(
    client: TestClient, caplog: pytest.LogCaptureFixture
) -> None:
    # Assert on the records that actually reach the stdlib handler, after structlog's
    # processors ran, so this also checks that the request_id context var is merged in.
    with caplog.at_level(logging.INFO, logger="astrovision.http"):
        client.get("/api/v1/health", headers={"X-Request-ID": "trace-xyz"})
    events = [
        r.msg for r in caplog.records if r.name == "astrovision.http" and isinstance(r.msg, dict)
    ]
    request_events = [e for e in events if e.get("event") == "request"]
    assert len(request_events) == 1
    entry = request_events[0]
    assert entry["request_id"] == "trace-xyz"
    assert entry["method"] == "GET"
    assert entry["path"] == "/api/v1/health"
    assert entry["status"] == 200
    assert entry["duration_ms"] >= 0
    assert entry["level"] == "info"
    assert entry["timestamp"].endswith("Z")


def test_cors_allows_configured_dev_origin(client: TestClient) -> None:
    response = client.get("/api/v1/health", headers={"Origin": "http://localhost:5173"})
    assert response.headers["access-control-allow-origin"] == "http://localhost:5173"
    assert "X-Request-ID" in response.headers["access-control-expose-headers"]


def test_cors_rejects_unknown_origin(client: TestClient) -> None:
    response = client.get("/api/v1/health", headers={"Origin": "https://evil.example"})
    assert "access-control-allow-origin" not in response.headers
