"""The frontend's API fixtures must be exactly what the API returns today.

frontend/src/test/fixtures/*.json are recorded from this backend by
scripts/export_api_fixtures.py, and the frontend tests validate them against its Zod schemas.
If this test fails, the API changed: re-run the script and check that the frontend schemas
still accept the new responses.
"""

from __future__ import annotations

import importlib.util
import json
from pathlib import Path
from types import ModuleType
from typing import Any

import pytest

REPO = Path(__file__).resolve().parents[2]
SCRIPT = REPO / "scripts" / "export_api_fixtures.py"


def load_exporter() -> ModuleType:
    spec = importlib.util.spec_from_file_location("export_api_fixtures", SCRIPT)
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def normalise(value: Any) -> Any:
    """Floats to 12 significant digits; everything else unchanged.

    The fixtures hold SGP4-computed floats, and C runtimes (MSVC/UCRT vs glibc) differ in the
    last ulps of sin/cos/atan2, so regenerating on another platform changes the 16th digit.
    The contract is the response shape, names, types and meaning, which 12 digits still pin
    down (a change of units or frame would alter far more than that).
    """
    if isinstance(value, float):
        return float(f"{value:.12g}")
    if isinstance(value, list):
        return [normalise(v) for v in value]
    if isinstance(value, dict):
        return {k: normalise(v) for k, v in value.items()}
    return value


def test_frontend_fixtures_match_current_api() -> None:
    exporter = load_exporter()
    recorded = exporter.record()
    assert set(recorded) == set(exporter.REQUESTS)
    for name, body in recorded.items():
        path = exporter.OUT_DIR / f"{name}.json"
        if not path.exists():
            pytest.fail(f"{path} is missing: run scripts/export_api_fixtures.py")
        committed = json.loads(path.read_text(encoding="utf-8"))
        assert normalise(committed) == normalise(body), (
            f"{path.name} is stale: run `uv run python scripts/export_api_fixtures.py`"
        )
