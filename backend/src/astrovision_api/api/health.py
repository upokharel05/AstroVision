"""Service health endpoint.

Health includes an engine self-check: a tiny computation with a known exact answer. A healthy
response therefore means the compiled C++ module is loaded *and* produces correct results, not
merely that the Python process is up.
"""

from __future__ import annotations

import math
from datetime import UTC, datetime
from typing import Literal

import astrovision_engine as engine
import structlog
from fastapi import APIRouter, Response, status
from pydantic import BaseModel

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


class HealthResponse(BaseModel):
    status: Literal["ok", "degraded"]
    service: str
    version: str
    engine: EngineStatus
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


@router.get("/health", response_model=HealthResponse)
def health(response: Response) -> HealthResponse:
    """Liveness plus a correctness self-check of the orbital engine."""
    engine_status = _engine_self_check()
    healthy = engine_status.self_check == "pass"
    if not healthy:
        log.error("engine_self_check_failed", detail=engine_status.detail)
        response.status_code = status.HTTP_503_SERVICE_UNAVAILABLE
    return HealthResponse(
        status="ok" if healthy else "degraded",
        service="astrovision-api",
        version=__version__,
        engine=engine_status,
        server_time_utc=datetime.now(UTC),
    )
