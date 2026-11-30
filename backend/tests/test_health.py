from __future__ import annotations

from datetime import UTC, datetime, timedelta

import astrovision_engine as engine
import pytest
from fastapi.testclient import TestClient


def test_health_reports_versions_and_passing_engine_self_check(client: TestClient) -> None:
    response = client.get("/api/v1/health")
    assert response.status_code == 200
    body = response.json()
    assert body["status"] == "ok"
    assert body["service"] == "astrovision-api"
    assert body["engine"] == {"version": engine.__version__, "self_check": "pass", "detail": None}
    server_time = datetime.fromisoformat(body["server_time_utc"])
    assert server_time.tzinfo is not None
    assert abs(server_time - datetime.now(UTC)) < timedelta(minutes=1)


def test_health_degrades_with_503_when_engine_gives_wrong_answer(
    client: TestClient, monkeypatch: pytest.MonkeyPatch
) -> None:
    monkeypatch.setattr(engine, "gmst_iau82", lambda jd: 0.0)
    response = client.get("/api/v1/health")
    assert response.status_code == 503
    body = response.json()
    assert body["status"] == "degraded"
    assert body["engine"]["self_check"] == "fail"
    assert "gmst" in body["engine"]["detail"]


def test_health_degrades_when_engine_raises(
    client: TestClient, monkeypatch: pytest.MonkeyPatch
) -> None:
    def boom(_: object) -> float:
        raise engine.AstroVisionError("simulated engine failure")

    monkeypatch.setattr(engine, "gmst_iau82", boom)
    response = client.get("/api/v1/health")
    assert response.status_code == 503
    assert response.json()["engine"]["detail"] == "simulated engine failure"


def test_unknown_route_is_404(client: TestClient) -> None:
    assert client.get("/api/v1/does-not-exist").status_code == 404


def test_health_reports_a_passing_database_check(client: TestClient) -> None:
    assert client.get("/api/v1/health").json()["database"] == {"check": "pass", "detail": None}


def test_health_degrades_with_503_when_the_database_fails(
    client: TestClient, monkeypatch: pytest.MonkeyPatch
) -> None:
    from sqlalchemy.exc import OperationalError
    from sqlalchemy.orm import Session

    def broken(*_: object, **__: object) -> object:
        raise OperationalError("SELECT 1", {}, Exception("disk I/O error"))

    monkeypatch.setattr(Session, "execute", broken)
    response = client.get("/api/v1/health")
    assert response.status_code == 503
    body = response.json()
    assert body["status"] == "degraded"
    assert body["engine"]["self_check"] == "pass"
    # Only the exception type is exposed, never the driver's message.
    assert body["database"] == {"check": "fail", "detail": "OperationalError"}
