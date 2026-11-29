"""Generate Sun / pass / shadow reference data with Skyfield + JPL DE421 (run once, offline).

The output is committed (engine/tests/data/skyfield/sun_passes_reference.json) so the tests
need neither the 17 MB ephemeris nor network access. Re-run only to extend the cases:

    uv run python scripts/generate_skyfield_references.py <dir-for-de421>

Skyfield's conventions are recorded with the data: its satellite frames use GMST82 without
the kinematic equation-of-equinoxes terms (AstroVision's TemeEquinox.GMST82) and its built-in
IERS DUT1; it applies no polar motion with the built-in timescale.
"""

from __future__ import annotations

import json
import sys
from datetime import UTC, datetime
from pathlib import Path

import numpy as np
import skyfield
from skyfield.api import EarthSatellite, Loader, wgs84
from skyfield.framelib import itrs

REPO = Path(__file__).resolve().parents[1]
OUT = REPO / "engine" / "tests" / "data" / "skyfield" / "sun_passes_reference.json"

# ISS from the CelesTrak fixture (engine/tests/data/celestrak/stations-2026-11-28.tle).
ISS = (
    "1 25544U 98067A   26332.04031741  .00004674  00000+0  90938-4 0  9999",
    "2 25544  51.6312 209.2135 0007395  72.8625 287.3173 15.49639368597158",
)
SITES = {
    "boulder": (40.015, -105.27, 1655.0),
    "cape-town": (-33.9, 18.4, 0.0),
    "tromso": (69.65, 18.96, 0.0),
    "singapore": (1.35, 103.82, 0.0),
}


def unix_ns(t) -> int:  # type: ignore[no-untyped-def]
    dt = t.utc_datetime()
    delta = dt - datetime(1970, 1, 1, tzinfo=UTC)
    return (delta.days * 86400 + delta.seconds) * 10**9 + delta.microseconds * 1000


def main() -> None:
    load = Loader(sys.argv[1] if len(sys.argv) > 1 else ".")
    ts = load.timescale(builtin=True)
    eph = load("de421.bsp")
    earth, sun = eph["earth"], eph["sun"]

    # 1. Sun: apparent geocentric position in ITRS, 2000-2050.
    sun_cases = []
    instants = [
        (2026, m, d, 12)
        for m in range(1, 13)
        for d in (1, 8, 15, 22, 29)
        if not (m == 2 and d == 29)
    ]
    instants += [
        (y, 6, 21, 0) for y in (2000, 2005, 2010, 2015, 2020, 2030, 2035, 2040, 2045, 2050)
    ]
    instants += [(y, 12, 21, 0) for y in (2000, 2010, 2020, 2030, 2040, 2050)]
    for y, mo, d, h in instants:
        t = ts.utc(y, mo, d, h)
        xyz_km = earth.at(t).observe(sun).apparent().frame_xyz(itrs).km
        sun_cases.append(
            {"unix_ns": unix_ns(t), "dut1_s": float(t.dut1), "itrs_km": [float(v) for v in xyz_km]}
        )

    # 2. Passes of the ISS over several sites, 3 days, at 0° and 10° minimum elevation.
    sat = EarthSatellite(*ISS, "ISS (ZARYA)", ts)
    t0, t1 = ts.utc(2026, 11, 28, 1), ts.utc(2026, 12, 1, 1)
    pass_cases = []
    for name, (lat, lon, h_m) in SITES.items():
        site = wgs84.latlon(lat, lon, elevation_m=h_m)
        for min_el in (0.0, 10.0):
            times, events = sat.find_events(site, t0, t1, altitude_degrees=min_el)
            rows = []
            for t, kind in zip(times, events, strict=True):
                alt, az, dist = (sat - site).at(t).altaz()
                rows.append(
                    {
                        "kind": ["rise", "culmination", "set"][int(kind)],
                        "unix_ns": unix_ns(t),
                        "elevation_deg": float(alt.degrees),
                        "azimuth_deg": float(az.degrees),
                        "range_km": float(dist.km),
                        "sunlit": bool(sat.at(t).is_sunlit(eph)),
                    }
                )
            pass_cases.append(
                {
                    "site": name,
                    "lat": lat,
                    "lon": lon,
                    "height_m": h_m,
                    "min_elevation_deg": min_el,
                    "events": rows,
                }
            )

    # 3. ISS shadow transitions over 24 h, from is_sunlit sampled every second.
    ts_grid = ts.utc(2026, 11, 28, 1, 0, np.arange(0, 86400, 1.0))
    lit = sat.at(ts_grid).is_sunlit(eph)
    changes = np.nonzero(lit[1:] != lit[:-1])[0]
    transitions = [
        {"unix_ns": unix_ns(ts_grid[int(i) + 1]), "to_sunlit": bool(lit[int(i) + 1])}
        for i in changes
    ]

    data = {
        "provenance": {
            "generator": "scripts/generate_skyfield_references.py",
            "skyfield": skyfield.__version__,
            "ephemeris": "JPL DE421 (de421.bsp)",
            "conventions": "Skyfield satellite frames: GMST82 without kinematic EoE terms "
            "(TemeEquinox.GMST82), built-in DUT1, no polar motion. Sun: apparent position "
            "(light time, aberration, deflection). is_sunlit: Sun-centre line-of-sight test.",
            "find_events_precision": "Skyfield resolves events to about 0.5 s",
            "generated_utc": datetime.now(UTC).isoformat(timespec="seconds"),
        },
        "iss_tle": list(ISS),
        "dut1_s_at_window_start": float(t0.dut1),
        "sun": sun_cases,
        "passes": pass_cases,
        "shadow_window": {"start_unix_ns": unix_ns(ts_grid[0]), "step_s": 1.0},
        "shadow_transitions": transitions,
    }
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(json.dumps(data, indent=1) + "\n", encoding="utf-8", newline="\n")
    n_events = sum(len(c["events"]) for c in pass_cases)
    print(
        f"wrote {OUT}: {len(sun_cases)} sun cases, {n_events} pass events, "
        f"{len(transitions)} shadow transitions"
    )


if __name__ == "__main__":
    main()
