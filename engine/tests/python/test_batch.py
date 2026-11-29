"""PropagatorBatch through the Python bindings: equal to the per-satellite path."""

from __future__ import annotations

import json
import math
from datetime import UTC, datetime
from pathlib import Path

import astrovision_engine as av
import numpy as np

FIXTURE = Path(__file__).resolve().parents[1] / "data" / "celestrak" / "stations-2026-11-28.json"


def fixture_propagators() -> list[av.Sgp4Propagator]:
    records = json.loads(FIXTURE.read_text(encoding="utf-8"), parse_float=str, parse_int=str)
    return [av.Sgp4Propagator(av.parse_omm({k: str(v) for k, v in r.items()})) for r in records]


def test_batch_equals_per_satellite_calls_bit_for_bit() -> None:
    props = fixture_propagators()
    batch = av.PropagatorBatch(props)
    assert len(batch) == 18
    when = datetime(2026, 11, 28, 12, 0, 0, tzinfo=UTC)
    eop = av.EarthOrientation(ut1_minus_utc_s=-0.1)
    out = av.positions_at(batch, when, eop)

    assert out.position_itrf_km.shape == (18, 3)
    assert out.latitude_rad.shape == (18,)
    assert out.status.dtype == np.uint8
    for i, prop in enumerate(props):
        sample = av.propagate_checked(prop, when)
        assert sample.ok and out.status[i] == 0
        r, v = av.teme_to_itrf(sample.position_teme_km, sample.velocity_teme_km_s, when, eop)
        g = av.itrf_to_geodetic(r)
        assert tuple(out.position_itrf_km[i]) == r
        assert tuple(out.velocity_itrf_km_s[i]) == v
        assert out.latitude_rad[i] == g.latitude_rad
        assert out.longitude_rad[i] == g.longitude_rad
        assert out.height_km[i] == g.height_km


def test_decayed_objects_are_flagged_with_nan_rows() -> None:
    props = fixture_propagators()
    batch = av.PropagatorBatch(props)
    out = av.positions_at(batch, datetime(2027, 3, 1, tzinfo=UTC))  # GXIBA-1 has decayed
    gxiba = next(i for i, p in enumerate(props) if p.elements.catalog_number == 67685)
    assert out.status[gxiba] == int(av.Sgp4Status.DECAYED)
    assert all(math.isnan(x) for x in out.position_itrf_km[gxiba])
    assert math.isnan(out.latitude_rad[gxiba])


def test_checked_propagation_never_reports_a_recovered_orbit() -> None:
    minotaur = av.Sgp4Propagator(
        av.parse_tle(
            "1 28872U 05037B   05333.02012661  .25992681  00000-0  24476-3 0  1534",
            "2 28872  96.4736 157.9986 0303955 244.0492 110.6523 16.46015938 10708",
        )
    )
    assert minotaur.propagate_minutes(120.0).ok  # raw SGP4's spurious "recovery"
    assert minotaur.propagate_checked_minutes(120.0).status == av.Sgp4Status.DECAYED


def test_empty_batch() -> None:
    out = av.positions_at(av.PropagatorBatch([]), datetime(2026, 1, 1, tzinfo=UTC))
    assert out.position_itrf_km.shape == (0, 3)
