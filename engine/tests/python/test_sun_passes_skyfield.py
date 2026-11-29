"""Sun, shadow and pass prediction cross-checked against Skyfield + JPL DE421.

The reference data was generated once by scripts/generate_skyfield_references.py and is
committed (engine/tests/data/skyfield/), so these tests need neither the ephemeris nor the
network. Each tolerance below is derived from a stated error source, not fitted.
"""

from __future__ import annotations

import json
import math
from pathlib import Path
from typing import Any

import astrovision_engine as av
import numpy as np
import pytest

DATA = Path(__file__).resolve().parents[1] / "data" / "skyfield" / "sun_passes_reference.json"
REF = json.loads(DATA.read_text(encoding="utf-8"))
NS = 10**9

# Skyfield's satellite frames use GMST82 without the kinematic equinox terms.
EQUINOX = av.TemeEquinox.GMST82


def iss() -> av.Sgp4Propagator:
    line1, line2 = REF["iss_tle"]
    return av.Sgp4Propagator(av.parse_tle(line1, line2))


@pytest.mark.parametrize("case", REF["sun"], ids=lambda c: str(c["unix_ns"]))
def test_sun_direction_matches_de421(case: dict[str, Any]) -> None:
    # Low-precision series vs the DE421 apparent position. Budget: 0.01° (Vallado Alg. 29),
    # covering the truncated series, UT1 used for TDB (~0.0008°) and the missing nutation.
    # Skyfield extrapolates DUT1 past the leap-second table (to −2.5 s in 2050), which the
    # engine rejects as |UT1−UTC| > 1 s; giving the UT1 instant directly with DUT1 = 0 is
    # the identical rotation.
    ut1_ns = case["unix_ns"] + round(case["dut1_s"] * NS)
    mod = av.sun_position_mod_km(av.julian_date_from_unix_ns(ut1_ns))
    itrf, _ = av.teme_to_itrf_unix_ns(mod, (0.0, 0.0, 0.0), ut1_ns, av.EarthOrientation(), EQUINOX)
    ours, ref = np.array(itrf), np.array(case["itrs_km"])
    cos_angle = np.dot(ours, ref) / (np.linalg.norm(ours) * np.linalg.norm(ref))
    assert math.degrees(math.acos(min(1.0, cos_angle))) < 0.01
    # Distance: the two-term series omits the Earth's motion about the Earth-Moon barycentre
    # (4 670 km = 3.1e-5) and planetary perturbations (a few 1e-5); measured worst 8.4e-5
    # over 2000-2050. Distance does not affect the shadow test, only direction does.
    assert abs(np.linalg.norm(ours) / np.linalg.norm(ref) - 1.0) < 1.5e-4


def _events(search: av.PassSearch) -> list[tuple[str, av.PassPoint]]:
    out: list[tuple[str, av.PassPoint]] = []
    for p in search.passes:
        if not p.starts_before_window:
            out.append(("rise", p.rise))
        out.append(("culmination", p.culmination))
        if not p.ends_after_window:
            out.append(("set", p.set))
    return out


@pytest.mark.parametrize(
    "case", REF["passes"], ids=lambda c: f"{c['site']}-{c['min_elevation_deg']:g}deg"
)
def test_pass_events_match_skyfield(case: dict[str, Any]) -> None:
    observer = av.Observer(
        av.Geodetic.from_degrees(case["lat"], case["lon"], case["height_m"] / 1000.0)
    )
    start = REF["shadow_window"]["start_unix_ns"]
    search = av.find_passes_unix_ns(
        iss(),
        observer,
        start,
        start + 3 * 86400 * NS,
        math.radians(case["min_elevation_deg"]),
        eop=av.EarthOrientation(REF["dut1_s_at_window_start"]),
        equinox=EQUINOX,
    )
    assert search.status == av.Sgp4Status.OK
    ours = _events(search)
    # Same events in the same order: no pass missed or invented, including grazing ones.
    assert [k for k, _ in ours] == [e["kind"] for e in case["events"]]
    for (kind, point), ref in zip(ours, case["events"], strict=True):
        dt_s = (point.unix_ns - ref["unix_ns"]) / NS
        if kind == "culmination":
            # Elevation is flat at the maximum, so its time is ill-conditioned while its
            # value is not; compare the value tightly and the time loosely.
            assert abs(math.degrees(point.elevation_rad) - ref["elevation_deg"]) < 1e-3
            assert abs(dt_s) < 1.0
        else:
            # Skyfield's find_events resolves to ~0.5 s; ours bisects to 1 ms.
            assert abs(dt_s) < 0.5
            assert abs(math.degrees(point.elevation_rad) - case["min_elevation_deg"]) < 1e-3
            az_diff = (math.degrees(point.azimuth_rad) - ref["azimuth_deg"] + 180) % 360 - 180
            assert abs(az_diff) < 0.05  # ≤ 0.5 s of azimuth motion at the horizon


def test_shadow_transitions_match_skyfield() -> None:
    # Skyfield reports each transition as the first 1 s sample after it, so the true instant
    # lies in (t − 1 s, t]. Ours, bisected to 1 ms, must fall in that interval. The Sun's
    # 0.01° error moves the boundary by ≤ ~0.2 s in LEO.
    prop = iss()
    dut1_ns = round(REF["dut1_s_at_window_start"] * NS)

    def sunlit(ns: int) -> bool:
        sample = prop.propagate_unix_ns(ns)
        sun = av.sun_position_mod_km(av.julian_date_from_unix_ns(ns + dut1_ns))
        return av.is_sunlit(sample.position_teme_km, sun)

    transitions = REF["shadow_transitions"]
    assert len(transitions) >= 30  # ~15.5 orbits in 24 h, two crossings each
    for tr in transitions:
        lo, hi = tr["unix_ns"] - 30 * NS, tr["unix_ns"] + 30 * NS
        assert sunlit(lo) != tr["to_sunlit"]
        assert sunlit(hi) == tr["to_sunlit"]
        while hi - lo > 10**6:
            mid = (lo + hi) // 2
            if sunlit(mid) == tr["to_sunlit"]:
                hi = mid
            else:
                lo = mid
        offset_s = (hi - tr["unix_ns"]) / NS
        assert -1.2 < offset_s <= 0.2, offset_s


def test_pass_sunlit_flags_match_skyfield() -> None:
    # Skyfield's per-event `sunlit` vs ours at the culmination, skipping instants within 2 s
    # of a shadow transition (where 0.01° of Sun error can flip the answer).
    boundary_ns = [t["unix_ns"] for t in REF["shadow_transitions"]]
    window_end = REF["shadow_window"]["start_unix_ns"] + 86400 * NS
    checked = 0
    for case in REF["passes"]:
        observer = av.Observer(
            av.Geodetic.from_degrees(case["lat"], case["lon"], case["height_m"] / 1000.0)
        )
        start = REF["shadow_window"]["start_unix_ns"]
        search = av.find_passes_unix_ns(
            iss(),
            observer,
            start,
            window_end,
            math.radians(case["min_elevation_deg"]),
            eop=av.EarthOrientation(REF["dut1_s_at_window_start"]),
            equinox=EQUINOX,
        )
        culminations = [e for e in case["events"] if e["kind"] == "culmination"]
        for p, ref in zip(search.passes, culminations, strict=False):
            t = p.culmination.unix_ns
            if min(abs(t - b) for b in boundary_ns) < 2 * NS:
                continue
            assert p.sunlit_at_culmination == ref["sunlit"]
            checked += 1
    assert checked > 20


def test_sky_at_matches_single_satellite_look_angles() -> None:
    observer = av.Observer(av.Geodetic.from_degrees(40.015, -105.27, 1.655))
    prop = iss()
    batch = av.PropagatorBatch([prop, prop])
    ns = REF["passes"][0]["events"][1]["unix_ns"]  # a Boulder culmination
    sky = batch.sky_at_unix_ns(observer, ns)
    sample = prop.propagate_checked_unix_ns(ns)
    itrf, vel = av.teme_to_itrf_unix_ns(sample.position_teme_km, sample.velocity_teme_km_s, ns)
    look = av.look_angles(observer, itrf, vel)
    assert sky.elevation_rad[0] == look.elevation_rad
    assert sky.azimuth_rad[1] == look.azimuth_rad
    assert sky.range_km[0] == look.range_km
    assert list(sky.status) == [0, 0]
    assert sky.sunlit.dtype == np.bool_
