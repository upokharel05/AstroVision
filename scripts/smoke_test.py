"""Smoke test of a running AstroVision deployment (the compose stack), standard library only.

    python scripts/smoke_test.py http://127.0.0.1:8080

Expects the database to hold exactly the committed CelesTrak fixture:
    docker compose run --rm --no-deps -v "$PWD/engine/tests/data/celestrak:/fixtures:ro" \
        api astrovision import /fixtures/stations-2026-11-28.json --group stations

Checks, through the nginx front end:
  1. health: service up, engine self-check and database check pass;
  2. the console: index, hashed assets, Cesium runtime files, SPA fallback, 404 for missing
     assets, and the security headers (strict CSP without 'unsafe-eval');
  3. the proxy: read-only (POST refused), request IDs passed through, gzip;
  4. results: the deployed engine (Linux, GCC) reproduces the committed API fixtures
     (produced on Windows, MSVC) for state, decay, ground track, positions, passes and sky.
     Numbers must agree to 1e-9 relative (1e-9 absolute near zero) and times to 1 ms.
"""

from __future__ import annotations

import argparse
import ast
import gzip
import json
import math
import sys
import time
import urllib.error
import urllib.request
from datetime import datetime
from pathlib import Path
from typing import Any

FIXTURES = Path(__file__).resolve().parents[1] / "frontend" / "src" / "test" / "fixtures"
EXPORT = Path(__file__).resolve().parent / "export_api_fixtures.py"
# Fixtures whose request is fully determined by explicit times (no "now").
COMPARED = [
    "state-25544",
    "state-67685-decayed",
    "ground-track-25544",
    "positions",
    "passes-25544-boulder",
    "sky-boulder",
]
# Provenance differs by design: the fixture came from a CelesTrak fetch, the smoke database
# from `astrovision import` (provider "file").
IGNORED_KEYS = {"provider", "source_group", "fetched_at", "fetch_id"}
REL_TOL = 1e-9
ABS_TOL = 1e-9
TIME_TOL_S = 1e-3

failures: list[str] = []
worst = {"number": 0.0, "time_s": 0.0}


def check(condition: bool, message: str) -> None:
    print(("  ok    " if condition else "  FAIL  ") + message)
    if not condition:
        failures.append(message)


def request(
    base: str, path: str, method: str = "GET", headers: dict[str, str] | None = None
) -> tuple[int, dict[str, str], bytes]:
    req = urllib.request.Request(base + path, method=method, headers=headers or {})
    try:
        with urllib.request.urlopen(req, timeout=60) as r:
            return r.status, {k.lower(): v for k, v in r.headers.items()}, r.read()
    except urllib.error.HTTPError as e:
        return e.code, {k.lower(): v for k, v in e.headers.items()}, e.read()


def wait_until_healthy(base: str, timeout_s: float) -> dict[str, Any]:
    deadline = time.monotonic() + timeout_s
    while True:
        try:
            status, _, body = request(base, "/api/v1/health")
            if status == 200:
                result: dict[str, Any] = json.loads(body)
                return result
        except (urllib.error.URLError, ConnectionError, TimeoutError):
            pass
        if time.monotonic() > deadline:
            raise SystemExit(f"{base} did not become healthy within {timeout_s:.0f} s")
        time.sleep(2)


def as_time(value: str) -> datetime | None:
    if len(value) < 20 or value[4] != "-" or "T" not in value:
        return None
    try:
        return datetime.fromisoformat(value.replace("Z", "+00:00"))
    except ValueError:
        return None


def compare(expected: Any, actual: Any, path: str) -> None:
    """Structural comparison with numeric and time tolerances; records the first mismatches."""
    if len(failures) > 20:
        return
    if isinstance(expected, dict) and isinstance(actual, dict):
        keys = (set(expected) | set(actual)) - IGNORED_KEYS
        for k in sorted(keys):
            if k not in expected or k not in actual:
                failures.append(f"{path}.{k}: present on one side only")
                continue
            compare(expected[k], actual[k], f"{path}.{k}")
    elif isinstance(expected, list) and isinstance(actual, list):
        if len(expected) != len(actual):
            failures.append(f"{path}: length {len(actual)} != expected {len(expected)}")
            return
        for i, (e, a) in enumerate(zip(expected, actual, strict=True)):
            compare(e, a, f"{path}[{i}]")
    elif isinstance(expected, bool) or isinstance(actual, bool):
        if expected != actual:
            failures.append(f"{path}: {actual!r} != expected {expected!r}")
    elif isinstance(expected, int | float) and isinstance(actual, int | float):
        diff = abs(expected - actual)
        if diff > ABS_TOL:
            worst["number"] = max(worst["number"], diff / max(abs(expected), 1e-300))
        if not math.isclose(expected, actual, rel_tol=REL_TOL, abs_tol=ABS_TOL):
            failures.append(f"{path}: {actual!r} != expected {expected!r}")
    elif isinstance(expected, str) and isinstance(actual, str) and (te := as_time(expected)):
        ta = as_time(actual)
        if ta is None:
            failures.append(f"{path}: {actual!r} is not a time (expected {expected!r})")
            return
        diff_s = abs((ta - te).total_seconds())
        worst["time_s"] = max(worst["time_s"], diff_s)
        if diff_s > TIME_TOL_S:
            failures.append(f"{path}: {actual} != expected {expected}")
    elif expected != actual:
        failures.append(f"{path}: {actual!r} != expected {expected!r}")


def fixture_requests() -> dict[str, str]:
    """The request paths, read from the script that recorded the fixtures (one source).

    Parsed with ast.literal_eval, so nothing from that script is executed.
    """
    tree = ast.parse(EXPORT.read_text(encoding="utf-8"))
    for node in tree.body:
        if isinstance(node, ast.AnnAssign) and getattr(node.target, "id", None) == "REQUESTS":
            assert node.value is not None
            requests: dict[str, str] = ast.literal_eval(node.value)
            return requests
    raise SystemExit(f"REQUESTS not found in {EXPORT}")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("base_url", help="e.g. http://127.0.0.1:8080")
    parser.add_argument("--timeout", type=float, default=120.0, help="seconds to wait for health")
    args = parser.parse_args()
    base = args.base_url.rstrip("/")

    print("health")
    health = wait_until_healthy(base, args.timeout)
    check(health["status"] == "ok", f"status {health['status']}")
    check(health["engine"]["self_check"] == "pass", "engine self-check passes")
    check(health["database"]["check"] == "pass", "database check passes")

    print("console")
    status, headers, body = request(base, "/")
    check(status == 200 and b'<div id="root">' in body, "index.html served")
    csp = headers.get("content-security-policy", "")
    check("script-src 'self' 'wasm-unsafe-eval';" in csp, "CSP restricts scripts to this origin")
    check(
        "'unsafe-eval'" not in csp and "'unsafe-inline'" not in csp.split("style-src")[0],
        "CSP forbids eval and inline script",
    )
    check("frame-ancestors 'none'" in csp, "CSP forbids framing")
    for name in ("x-content-type-options", "referrer-policy", "permissions-policy"):
        check(name in headers, f"{name} header present")
    check(headers.get("cache-control") == "no-cache", "index.html is revalidated")
    asset = body.decode().split('src="', 1)[1].split('"', 1)[0]
    status, headers, _ = request(base, asset)
    check(
        status == 200 and "immutable" in headers.get("cache-control", ""),
        f"{asset} cached immutable",
    )
    status, _, _ = request(base, "/cesium/Assets/Textures/NaturalEarthII/tilemapresource.xml")
    check(status == 200, "Cesium offline imagery served")
    check(request(base, "/assets/missing.js")[0] == 404, "missing asset is 404, not index.html")
    check(request(base, "/some/client/route")[0] == 200, "unknown page falls back to index.html")

    print("proxy")
    check(request(base, "/api/v1/health", method="POST")[0] == 403, "non-GET API request refused")
    _, headers, _ = request(base, "/api/v1/health", headers={"X-Request-ID": "smoke-123"})
    check(headers.get("x-request-id") == "smoke-123", "X-Request-ID passed through")
    status, headers, body = request(
        base, "/api/v1/positions?time=2026-11-28T12:00:00Z", headers={"Accept-Encoding": "gzip"}
    )
    check(headers.get("content-encoding") == "gzip", "API responses are gzip-compressed")
    positions = json.loads(gzip.decompress(body))
    check(
        status == 200 and positions["count"] == 18, f"{positions['count']} positions (18 expected)"
    )

    print("results equal the committed fixtures")
    for name, path in fixture_requests().items():
        if name not in COMPARED:
            continue
        before = len(failures)
        status, _, body = request(base, path)
        if status != 200:
            failures.append(f"{name}: HTTP {status}")
        else:
            compare(json.loads((FIXTURES / f"{name}.json").read_text()), json.loads(body), name)
        print(("  ok    " if len(failures) == before else "  FAIL  ") + name)
    print(
        f"  worst deviation: {worst['number']:.1e} relative, "
        f"{worst['time_s'] * 1e3:.3f} ms in times"
    )

    if failures:
        print(f"\n{len(failures)} failure(s):")
        for f in failures[:25]:
            print("  " + f)
        return 1
    print("\nall checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
