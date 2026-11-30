"""Service health endpoint.

Health includes an engine self-check: a tiny computation with a known exact answer. A healthy
response therefore means the compiled C++ module is loaded *and* produces correct results, not
merely that the Python process is up. It also checks that the database answers a query.

Container health checks and load balancers use this endpoint. It deliberately does not fail
on old orbital data: stale elements are reported per result and by /catalog/status, and
restarting the API would not make them fresher (docs/operations.md).
"""

from __future__ import annotations

import math
from datetime import UTC, datetime
from typing import Literal

import astrovision_engine as engine
import structlog
from fastapi import APIRouter, Request, Response, status
from pydantic import BaseModel
from sqlalchemy import text
from sqlalchemy.exc import SQLAlchemyError
from sqlalchemy.orm import Session, sessionmaker

from .. import __version__

router = APIRouter(tags=["system"])
log = structlog.get_logger("astrovision.health")

# J2000.0 = JD 2451545.0 exactly. At T = 0, IAU-82 GMST equals its constant term:
# 67310.54841 s = 280.46061837504°.
_J2000 = datetime(2000, 1, 1, 12, tzinfo=UTC)
_EXPECTED_JD = 2451545.0
_EXPECTED_GMST_RAD = math.radians(280.46061837504)
_GMST_TOLERANCE_RAD = 1e-9


class EngineStatus(BaseModel):
    version: str
    self_check: Literal["pass", "fail"]
    detail: str | None = None


class DatabaseStatus(BaseModel):
    check: Literal["pass", "fail"]
    detail: str | None = None


class HealthResponse(BaseModel):
    status: Literal["ok", "degraded"]
    service: str
    version: str
    engine: EngineStatus
    database: DatabaseStatus
    server_time_utc: datetime


def _engine_self_check() -> EngineStatus:
    try:
        jd = engine.to_julian_date(_J2000)
        gmst = engine.gmst_iau82(jd)
    except engine.AstroVisionError as exc:
        return EngineStatus(version=engine.__version__, self_check="fail", detail=str(exc))
    if jd.value != _EXPECTED_JD or abs(gmst - _EXPECTED_GMST_RAD) > _GMST_TOLERANCE_RAD:
        detail = f"unexpected result: jd={jd.value!r}, gmst={gmst!r} rad"
        return EngineStatus(version=engine.__version__, self_check="fail", detail=detail)
    return EngineStatus(version=engine.__version__, self_check="pass")


def _database_check(sessions: sessionmaker[Session]) -> DatabaseStatus:
    try:
        with sessions() as session:
            session.execute(text("SELECT 1")).scalar_one()
    except SQLAlchemyError as exc:
        return DatabaseStatus(check="fail", detail=type(exc).__name__)
    return DatabaseStatus(check="pass")


@router.get("/health", response_model=HealthResponse)
def health(request: Request, response: Response) -> HealthResponse:
    """Liveness plus a correctness self-check of the orbital engine and a database query."""
    engine_status = _engine_self_check()
    database = _database_check(request.app.state.session_factory)
    healthy = engine_status.self_check == "pass" and database.check == "pass"
    if engine_status.self_check != "pass":
        log.error("engine_self_check_failed", detail=engine_status.detail)
    if database.check != "pass":
        log.error("database_check_failed", detail=database.detail)
    if not healthy:
        response.status_code = status.HTTP_503_SERVICE_UNAVAILABLE
    return HealthResponse(
        status="ok" if healthy else "degraded",
        service="astrovision-api",
        version=__version__,
        engine=engine_status,
        database=database,
        server_time_utc=datetime.now(UTC),
    )
