"""Observer analysis endpoints: /satellites/{id}/passes and /sky (fixed clock 2026-11-28T12:00Z).

Pass times are checked end to end against the committed Skyfield + DE421 reference
(engine/tests/data/skyfield/), which used the same ISS element set.
"""

from __future__ import annotations

import json
import math
from datetime import datetime
from typing import Any

import astrovision_engine as av
import pytest
from fastapi.testclient import TestClient

from .conftest import REPO_ROOT
from .test_api_satellites import API, ISS, get

REFERENCE = json.loads(
    (REPO_ROOT / "engine" / "tests" / "data" / "skyfield" / "sun_passes_reference.json").read_text(
        encoding="utf-8"
    )
)
BOULDER = {"lat": 40.015, "lon": -105.27, "height_m": 1655.0}
GXIBA_1 = 67685


def ts(text: str) -> float:
    return datetime.fromisoformat(text).timestamp()


def test_passes_match_skyfield_reference(loaded_client: TestClient) -> None:
    ref = next(
        c for c in REFERENCE["passes"] if c["site"] == "boulder" and c["min_elevation_deg"] == 10
    )
    start = "2026-11-28T01:00:00Z"
    body = get(
        loaded_client,
        f"/satellites/{ISS}/passes",
        **BOULDER,
        start=start,
        days=2,
        min_elevation_deg=10,
    )
    assert body["sgp4_status"] == "OK" and body["stopped_at"] is None
    end_s = ts(body["end"])
    ref_events = [e for e in ref["events"] if e["unix_ns"] / 1e9 <= end_s]
    ours = [(k, p[k]) for p in body["passes"] for k in ("rise", "culmination", "set")]
    assert [k for k, _ in ours] == [e["kind"] for e in ref_events]
    for (kind, point), e in zip(ours, ref_events, strict=True):
        # The API applies no IERS data (DUT1 = 0); the reference used DUT1 = 0.086 s. That is
        # 0.086 s × 465 m/s × cos 40° ≈ 30 m of observer displacement: ≈ 0.004° at the
        # 454 km culmination range and milliseconds of timing. The engine-level test, with
        # the same conventions as Skyfield, agrees to 1.5e-4°. The 0.5 s allowance is
        # Skyfield's event resolution.
        assert abs(ts(point["time"]) - e["unix_ns"] / 1e9) < (1.0 if kind == "culmination" else 0.5)
        if kind == "culmination":
            assert point["elevation_deg"] == pytest.approx(e["elevation_deg"], abs=0.006)


def test_pass_fields_are_consistent(loaded_client: TestClient) -> None:
    body = get(loaded_client, f"/satellites/{ISS}/passes", **BOULDER, days=3, min_elevation_deg=0)
    assert body["start"].startswith("2026-11-28T12:00:00")
    assert body["passes"]
    assert "not spacecraft telemetry" in body["computed"]["method"]
    assert "refraction" in body["visibility_model"]
    for p in body["passes"]:
        rise, cul, set_ = (ts(p[k]["time"]) for k in ("rise", "culmination", "set"))
        assert rise < cul < set_
        assert p["duration_s"] == pytest.approx(set_ - rise, abs=1e-3)
        if p["visible"]:
            # Visible needs a dark observer, so some sampled instant has the Sun below -6°.
            assert rise <= ts(p["visible_from"]) <= ts(p["visible_until"]) <= set_
        else:
            assert p["visible_from"] is None and p["visible_until"] is None
        if p["sun_elevation_at_culmination_deg"] > 0:
            assert not (
                p["visible_from"] and ts(p["visible_from"]) <= cul <= ts(p["visible_until"])
            )
    # Late November, Boulder: ISS passes in evening/morning twilight exist within 3 days.
    assert any(p["visible"] for p in body["passes"])


def test_visible_pass_is_dark_and_sunlit_by_direct_engine_check(loaded_client: TestClient) -> None:
    body = get(loaded_client, f"/satellites/{ISS}/passes", **BOULDER, days=3, min_elevation_deg=0)
    raw = get(loaded_client, f"/satellites/{ISS}")["raw_omm"]
    prop = av.Sgp4Propagator(av.parse_omm(raw))
    observer = av.Observer(av.Geodetic.from_degrees(40.015, -105.27, 1.655))
    p = next(p for p in body["passes"] if p["visible"])
    when = datetime.fromisoformat(p["visible_from"])
    sun = av.sun_look_angles(observer, when)
    assert math.degrees(sun.elevation_rad) < -6.0
    sky = av.sky_at(av.PropagatorBatch([prop]), observer, when)
    assert bool(sky.sunlit[0])
    assert math.degrees(sky.elevation_rad[0]) >= 0.0


def test_passes_stop_at_decay(loaded_client: TestClient) -> None:
    # SGP4 predicts this CubeSat decays ~2027-01-06; a window across it stops there.
    body = get(
        loaded_client,
        f"/satellites/{GXIBA_1}/passes",
        lat=0,
        lon=0,
        start="2027-01-03T00:00:00Z",
        days=10,
        min_elevation_deg=0,
    )
    assert body["sgp4_status"] == "DECAYED"
    stopped = ts(body["stopped_at"])
    assert all(ts(p["set"]["time"]) <= stopped for p in body["passes"])


@pytest.mark.parametrize(
    ("params", "message"),
    [
        ({"days": 11}, "exceeds the limit"),
        ({"days": 0}, "greater than 0"),
        ({"twilight_deg": 5}, "less than or equal to 0"),
        ({"lat": 91}, "less than or equal to 90"),
    ],
)
def test_pass_input_limits(loaded_client: TestClient, params: dict[str, Any], message: str) -> None:
    response = loaded_client.get(f"{API}/satellites/{ISS}/passes", params={**BOULDER, **params})
    assert response.status_code == 422
    assert message in response.text


def test_passes_unknown_satellite(loaded_client: TestClient) -> None:
    response = loaded_client.get(f"{API}/satellites/1/passes", params=BOULDER)
    assert response.status_code == 404


# ---- sky ------------------------------------------------------------------------------------


def test_sky_lists_satellites_above_the_horizon_highest_first(loaded_client: TestClient) -> None:
    body = get(loaded_client, "/sky", **BOULDER)
    n = body["count"]
    for column in (
        "norad_id",
        "name",
        "azimuth_deg",
        "elevation_deg",
        "range_km",
        "range_rate_km_s",
        "sunlit",
        "visible",
        "freshness",
    ):
        assert len(body[column]) == n, column
    assert body["elevation_deg"] == sorted(body["elevation_deg"], reverse=True)
    assert all(e >= 0.0 for e in body["elevation_deg"])
    assert body["observer_in_darkness"] == (body["sun"]["elevation_deg"] < -6.0)
    if not body["observer_in_darkness"]:
        assert not any(body["visible"])


def test_sky_agrees_with_look_angles_endpoint(loaded_client: TestClient) -> None:
    # Find a time when the ISS is up over Boulder, then compare the two endpoints exactly.
    passes = get(loaded_client, f"/satellites/{ISS}/passes", **BOULDER, min_elevation_deg=0)
    when = passes["passes"][0]["culmination"]["time"]
    sky = get(loaded_client, "/sky", **BOULDER, time=when)
    i = sky["norad_id"].index(ISS)
    look = get(loaded_client, f"/satellites/{ISS}/look-angles", **BOULDER, time=when)
    assert sky["elevation_deg"][i] == look["elevation_deg"]
    assert sky["azimuth_deg"][i] == look["azimuth_deg"]
    assert sky["range_km"][i] == look["range_km"]


def test_sky_counts_satellites_sgp4_cannot_place(loaded_client: TestClient) -> None:
    after_decay = get(loaded_client, "/sky", lat=0, lon=0, time="2027-03-01T00:00:00Z")
    assert after_decay["not_placed"] >= 1
    assert GXIBA_1 not in after_decay["norad_id"]
