"""Record real API responses as frontend test fixtures (an API contract snapshot).

The backend runs in-process on the committed CelesTrak fixture with a fixed clock, so the
output is deterministic. backend/tests/test_api_contract.py regenerates these and fails if
they differ from the committed files, so an API change cannot silently break the frontend.

    uv run python scripts/export_api_fixtures.py
"""

from __future__ import annotations

import json
import sys
from pathlib import Path
from typing import Any

REPO = Path(__file__).resolve().parents[1]
OUT_DIR = REPO / "frontend" / "src" / "test" / "fixtures"

# Requests recorded (name -> path with query). Times are explicit so output is deterministic.
REQUESTS: dict[str, str] = {
    "catalog-status": "/api/v1/catalog/status",
    "satellites-recent": "/api/v1/satellites?sort=recently_fetched&limit=5",
    "satellites-search-iss": "/api/v1/satellites?q=ISS",
    "satellite-25544": "/api/v1/satellites/25544",
    "state-25544": "/api/v1/satellites/25544/state?time=2026-11-28T12:00:00Z",
    "state-67685-decayed": "/api/v1/satellites/67685/state?time=2027-03-01T00:00:00Z",
    "ground-track-25544": (
        "/api/v1/satellites/25544/ground-track"
        "?start=2026-11-28T12:00:00Z&end=2026-11-28T12:20:00Z&step_s=300"
    ),
    "positions": "/api/v1/positions?time=2026-11-28T12:00:00Z",
    "passes-25544-boulder": (
        "/api/v1/satellites/25544/passes?lat=40.015&lon=-105.27&height_m=1655"
        "&start=2026-11-28T12:00:00Z&days=2&min_elevation_deg=10"
    ),
    # During the evening ISS pass over Boulder (dark observer, sunlit ISS).
    "sky-boulder": "/api/v1/sky?lat=40.015&lon=-105.27&height_m=1655&time=2026-11-29T00:41:36Z",
}


def record() -> dict[str, Any]:
    sys.path.insert(0, str(REPO / "backend"))
    from astrovision_api.config import Settings
    from astrovision_api.main import create_app
    from fastapi.testclient import TestClient
    from tests.conftest import FakeClock, FixtureProvider, ingest

    clock = FakeClock()
    app = create_app(
        Settings(environment="test", log_level="WARNING", database_url="sqlite://"),
        clock=clock,
        provider=FixtureProvider(clock),
    )
    with TestClient(app) as client:
        assert ingest(app).outcome == "success"
        out: dict[str, Any] = {}
        for name, path in REQUESTS.items():
            response = client.get(path)
            response.raise_for_status()
            out[name] = response.json()
        return out


def serialise(data: Any) -> str:
    return json.dumps(data, indent=2, sort_keys=True, ensure_ascii=False) + "\n"


def main() -> None:
    OUT_DIR.mkdir(parents=True, exist_ok=True)
    for name, body in record().items():
        (OUT_DIR / f"{name}.json").write_text(serialise(body), encoding="utf-8", newline="\n")
        print(f"wrote {OUT_DIR / (name + '.json')}")


if __name__ == "__main__":
    main()
