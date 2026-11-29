"""REST API over the ingested CelesTrak fixture (fixed clock: 2026-11-28T12:00Z)."""

from __future__ import annotations

import json
import math
from datetime import UTC, datetime, timedelta
from typing import Any

import astrovision_engine as av
import pytest
from astrovision_api.ingestion.omm_json import decode_omm_json
from fastapi import FastAPI
from fastapi.testclient import TestClient

from .conftest import FIXED_NOW, FIXTURE_JSON, FakeClock, FixtureProvider, ingest

API = "/api/v1"
ISS = 25544


def get(client: TestClient, path: str, **params: Any) -> Any:
    response = client.get(f"{API}{path}", params=params)
    assert response.status_code == 200, response.text
    return response.json()


def iss_propagator(client: TestClient) -> av.Sgp4Propagator:
    raw = get(client, f"/satellites/{ISS}")["raw_omm"]
    return av.Sgp4Propagator(av.parse_omm(raw))


# ---- catalogue ------------------------------------------------------------------------------


def test_list_and_search(loaded_client: TestClient) -> None:
    body = get(loaded_client, "/satellites", limit=500)
    assert body["total"] == 18
    assert [s["norad_id"] for s in body["items"]] == sorted(s["norad_id"] for s in body["items"])

    assert get(loaded_client, "/satellites", q="zarya")["total"] == 1  # case-insensitive name
    assert get(loaded_client, "/satellites", q="25544")["items"][0]["name"] == "ISS (ZARYA)"
    # Designator prefix: 1998-067A (ZARYA), -067XT, -067YA, -067YC.
    assert get(loaded_client, "/satellites", q="1998-067")["total"] == 4
    assert get(loaded_client, "/satellites", q="%")["total"] == 0  # LIKE wildcards escaped
    page = get(loaded_client, "/satellites", limit=5, offset=15)
    assert (page["total"], len(page["items"])) == (18, 3)


def test_summary_carries_freshness(loaded_client: TestClient) -> None:
    iss = get(loaded_client, "/satellites", q="25544")["items"][0]
    assert iss["freshness"]["status"] == "current"
    # 2026-11-28T12:00:00Z minus epoch 00:58:03.424224
    expected = (FIXED_NOW - datetime(2026, 11, 28, 0, 58, 3, 424224, tzinfo=UTC)).total_seconds()
    assert iss["freshness"]["element_age_days"] == pytest.approx(expected / 86400, abs=1e-12)


def test_detail_values_come_from_the_engine(loaded_client: TestClient) -> None:
    body = get(loaded_client, f"/satellites/{ISS}")
    prop = iss_propagator(loaded_client)
    orbit = prop.mean_orbit
    assert body["mean_orbit"]["period_min"] == orbit.period_min
    assert body["mean_orbit"]["perigee_altitude_km"] == orbit.perigee_altitude_km
    assert body["mean_orbit"]["deep_space"] is False
    assert body["elements"]["eccentricity"] == 0.0007395
    assert body["elements"]["bstar_per_earth_radii"] == 9.0938e-5
    assert body["raw_omm"]["BSTAR"] == "9.0938e-5"  # the exact received text
    assert body["provenance"]["provider"] == "celestrak"
    assert len(body["provenance"]["content_sha256"]) == 64


def test_unknown_satellite_is_404_and_bad_ids_are_422(loaded_client: TestClient) -> None:
    assert loaded_client.get(f"{API}/satellites/99999").status_code == 404
    assert loaded_client.get(f"{API}/satellites/0").status_code == 422
    assert loaded_client.get(f"{API}/satellites/abc").status_code == 422


# ---- state ----------------------------------------------------------------------------------


def test_state_equals_direct_engine_computation(loaded_client: TestClient) -> None:
    when = "2026-11-28T13:30:00Z"
    body = get(loaded_client, f"/satellites/{ISS}/state", time=when)
    t = datetime(2026, 11, 28, 13, 30, tzinfo=UTC)
    sample = av.propagate(iss_propagator(loaded_client), t)
    r, v = av.teme_to_itrf(sample.position_teme_km, sample.velocity_teme_km_s, t)
    g = av.itrf_to_geodetic(r)

    assert body["sgp4_status"] == "OK"
    assert tuple(body["teme"]["position_km"].values()) == sample.position_teme_km
    assert tuple(body["itrf"]["position_km"].values()) == r
    assert tuple(body["itrf"]["velocity_km_s"].values()) == v
    assert body["geodetic"]["latitude_deg"] == math.degrees(g.latitude_rad)
    assert body["geodetic"]["longitude_deg"] == math.degrees(g.longitude_rad)
    assert body["geodetic"]["height_km"] == g.height_km
    # Physically plausible ISS state.
    assert 400 < body["geodetic"]["height_km"] < 440
    assert abs(body["geodetic"]["latitude_deg"]) <= 51.7
    # Every computed position is labelled as such.
    assert body["computed"]["calculated"] is True
    assert "not spacecraft telemetry" in body["computed"]["method"]
    assert "Earth orientation not applied" in body["computed"]["earth_orientation"]


def test_state_defaults_to_now(loaded_client: TestClient) -> None:
    body = get(loaded_client, f"/satellites/{ISS}/state")
    assert datetime.fromisoformat(body["time"]) == FIXED_NOW


@pytest.mark.parametrize(
    ("offset_days", "status"),
    [(0.5, "current"), (5, "aging"), (20, "stale"), (-20, "stale")],
)
def test_stale_elements_are_labelled_at_the_requested_time(
    loaded_client: TestClient, offset_days: float, status: str
) -> None:
    t = datetime(2026, 11, 28, 0, 58, 3, tzinfo=UTC) + timedelta(days=offset_days)
    body = get(loaded_client, f"/satellites/{ISS}/state", time=t.isoformat())
    assert body["freshness"]["status"] == status


def test_naive_time_is_rejected(loaded_client: TestClient) -> None:
    response = loaded_client.get(
        f"{API}/satellites/{ISS}/state", params={"time": "2026-11-28T12:00:00"}
    )
    assert response.status_code == 422


GXIBA_1 = 67685  # high-drag CubeSat: SGP4 predicts decay ~40 days after its epoch


def test_decayed_satellite_reports_status_without_positions(loaded_client: TestClient) -> None:
    body = get(loaded_client, f"/satellites/{GXIBA_1}/state", time="2027-03-01T00:00:00Z")
    assert body["sgp4_status"] == "DECAYED"
    assert body["teme"] is None and body["itrf"] is None and body["geodetic"] is None
    assert body["freshness"]["status"] == "stale"
    assert body["computed"]["calculated"] is True

    positions = get(loaded_client, "/positions", time="2027-03-01T00:00:00Z")
    assert {"norad_id": GXIBA_1, "sgp4_status": "DECAYED"} in positions["failed"]

    # A 7-day window (the maximum span) that contains the predicted decay (~2027-01-06).
    track = get(
        loaded_client,
        f"/satellites/{GXIBA_1}/ground-track",
        start="2027-01-01T00:00:00Z",
        end="2027-01-08T00:00:00Z",
        step_s=600,
    )
    # The track stops at the first failure and says why.
    assert track["sgp4_status"] == "DECAYED"
    assert 0 < len(track["points"]) < 7 * 144 + 1


# ---- ground track ---------------------------------------------------------------------------


def test_ground_track_defaults_to_one_period(loaded_client: TestClient) -> None:
    body = get(loaded_client, f"/satellites/{ISS}/ground-track", step_s=60)
    period_min = get(loaded_client, f"/satellites/{ISS}")["mean_orbit"]["period_min"]
    start, end = datetime.fromisoformat(body["start"]), datetime.fromisoformat(body["end"])
    assert start == FIXED_NOW
    assert (end - start).total_seconds() == pytest.approx(period_min * 60, abs=1e-3)
    # floor(span/step) steps plus the start point, plus the end point when not on the grid.
    assert len(body["points"]) == math.floor(period_min) + 2
    assert body["sgp4_status"] == "OK"
    lats = [p["latitude_deg"] for p in body["points"]]
    # Over one orbit the track reaches close to ±inclination.
    assert max(lats) > 51.0 and min(lats) < -51.0


def test_ground_track_points_equal_state_endpoint(loaded_client: TestClient) -> None:
    body = get(
        loaded_client,
        f"/satellites/{ISS}/ground-track",
        start="2026-11-28T12:00:00Z",
        end="2026-11-28T12:10:00Z",
        step_s=300,
    )
    assert [p["time"][11:19] for p in body["points"]] == ["12:00:00", "12:05:00", "12:10:00"]
    state = get(loaded_client, f"/satellites/{ISS}/state", time="2026-11-28T12:05:00Z")
    assert body["points"][1]["latitude_deg"] == state["geodetic"]["latitude_deg"]
    assert body["points"][1]["longitude_deg"] == state["geodetic"]["longitude_deg"]


@pytest.mark.parametrize(
    ("params", "message"),
    [
        ({"start": "2026-11-28T12:00:00Z", "end": "2026-11-28T11:00:00Z"}, "end must be after"),
        ({"start": "2026-11-28T00:00:00Z", "end": "2026-12-08T00:00:00Z"}, "exceeds the limit"),
        (
            {"start": "2026-11-28T00:00:00Z", "end": "2026-12-03T00:00:00Z", "step_s": 1},
            "points requested",
        ),
    ],
)
def test_ground_track_limits(
    loaded_client: TestClient, params: dict[str, Any], message: str
) -> None:
    response = loaded_client.get(f"{API}/satellites/{ISS}/ground-track", params=params)
    assert response.status_code == 422
    assert message in response.text


# ---- look angles ----------------------------------------------------------------------------


def test_look_angles_equal_direct_engine_computation(loaded_client: TestClient) -> None:
    params = {"lat": 40.015, "lon": -105.27, "height_m": 1655, "time": "2026-11-28T14:00:00Z"}
    body = get(loaded_client, f"/satellites/{ISS}/look-angles", **params)
    t = datetime(2026, 11, 28, 14, tzinfo=UTC)
    sample = av.propagate(iss_propagator(loaded_client), t)
    r, v = av.teme_to_itrf(sample.position_teme_km, sample.velocity_teme_km_s, t)
    la = av.look_angles(av.Observer(av.Geodetic.from_degrees(40.015, -105.27, 1.655)), r, v)
    assert body["azimuth_deg"] == math.degrees(la.azimuth_rad)
    assert body["elevation_deg"] == math.degrees(la.elevation_rad)
    assert body["range_km"] == la.range_km
    assert body["range_rate_km_s"] == la.range_rate_km_s
    assert body["above_horizon"] is (la.elevation_rad > 0)
    assert "no atmospheric refraction" in str(loaded_client.get("/openapi.json").json())


@pytest.mark.parametrize(
    "params",
    [
        {"lat": 91, "lon": 0},
        {"lat": 0, "lon": 181},
        {"lat": 0},
        {"lat": 0, "lon": 0, "height_m": 20000},
    ],
)
def test_look_angle_inputs_validated(loaded_client: TestClient, params: dict[str, Any]) -> None:
    assert (
        loaded_client.get(f"{API}/satellites/{ISS}/look-angles", params=params).status_code == 422
    )


# ---- positions and status -------------------------------------------------------------------


def test_positions_for_the_whole_catalogue(loaded_client: TestClient) -> None:
    body = get(loaded_client, "/positions", time="2026-11-28T12:00:00Z")
    assert body["count"] == 18
    assert body["failed"] == []
    columns = (
        "norad_id",
        "name",
        "latitude_deg",
        "longitude_deg",
        "height_km",
        "x_itrf_km",
        "y_itrf_km",
        "z_itrf_km",
        "freshness",
    )
    assert all(len(body[c]) == 18 for c in columns)
    assert set(body["freshness"]) == {"current"}
    assert body["computed"]["calculated"] is True


def test_positions_equal_the_state_endpoint_exactly(loaded_client: TestClient) -> None:
    """The batch path (one engine call) and the per-satellite path agree bit for bit."""
    t = "2026-11-28T12:34:56Z"
    body = get(loaded_client, "/positions", time=t)
    for i, norad in enumerate(body["norad_id"]):
        state = get(loaded_client, f"/satellites/{norad}/state", time=t)
        assert body["latitude_deg"][i] == state["geodetic"]["latitude_deg"]
        assert body["longitude_deg"][i] == state["geodetic"]["longitude_deg"]
        assert body["height_km"][i] == state["geodetic"]["height_km"]
        assert body["x_itrf_km"][i] == state["itrf"]["position_km"]["x"]
        assert body["z_itrf_km"][i] == state["itrf"]["position_km"]["z"]


def test_positions_batch_is_rebuilt_after_new_ingestion(
    app: FastAPI, loaded_client: TestClient, clock: FakeClock, provider: FixtureProvider
) -> None:
    before = get(loaded_client, "/positions", time="2026-11-28T12:00:00Z")
    records = decode_omm_json(FIXTURE_JSON.read_bytes())
    iss = next(r for r in records if r["NORAD_CAT_ID"] == "25544")
    provider.content = json.dumps(
        [{**iss, "EPOCH": "2026-11-28T10:00:00.000000", "MEAN_ANOMALY": "100.0"}]
    ).encode()
    clock.advance(hours=2)
    assert ingest(app).new == 1
    after = get(loaded_client, "/positions", time="2026-11-28T12:00:00Z")
    i = after["norad_id"].index(ISS)
    assert after["latitude_deg"][i] != before["latitude_deg"][before["norad_id"].index(ISS)]


def test_recently_fetched_sort(
    app: FastAPI, loaded_client: TestClient, clock: FakeClock, provider: FixtureProvider
) -> None:
    records = decode_omm_json(FIXTURE_JSON.read_bytes())
    css = next(r for r in records if r["NORAD_CAT_ID"] == "48274")
    provider.content = json.dumps([{**css, "EPOCH": "2026-11-28T09:00:00.000000"}]).encode()
    clock.advance(hours=2)
    ingest(app)
    first = get(loaded_client, "/satellites", sort="recently_fetched", limit=1)["items"][0]
    assert first["norad_id"] == 48274
    newest = get(loaded_client, "/satellites", sort="epoch_desc", limit=1)["items"][0]
    assert newest["norad_id"] == 48274  # its new epoch (09:00) is the latest in the catalogue
    assert loaded_client.get(f"{API}/satellites", params={"sort": "bogus"}).status_code == 422


def test_catalog_status(loaded_client: TestClient) -> None:
    body = get(loaded_client, "/catalog/status")
    assert body["satellites"] == 18
    # Some fixture objects (e.g. DUPLEX, epoch 2026-11-26T23:31) are older than others,
    # but all are within 3 days of the fixed clock.
    assert body["freshness_counts"] == {"current": 18, "aging": 0, "stale": 0}
    (fetch,) = body["latest_fetches"]
    assert (fetch["source_group"], fetch["outcome"], fetch["records_new"]) == (
        "stations",
        "success",
        18,
    )


def test_empty_catalogue_is_not_an_error(client: TestClient) -> None:
    assert get(client, "/satellites")["total"] == 0
    assert get(client, "/positions")["count"] == 0
    assert get(client, "/catalog/status")["satellites"] == 0
