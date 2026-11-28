"""OMM ↔ TLE consistency on real CelesTrak data (engine/tests/data/celestrak, 2026-11-28).

Both files encode the same GP element sets, but **the TLE is a lossy rendering of the OMM**:
for newer objects the OMM carries more digits than the fixed-width TLE fields can hold.
CelesTrak's TLE writer truncates eccentricity to 7 decimals and rounds B* and n̈/6 to 5
significant digits (both established from this fixture). The tests check:

  * fields that fit TLE precision agree bit for bit (epoch: within 2 ulp, see test_omm.cpp);
  * eccentricity, B* and n̈/6 obey exactly those quantisation rules (exact decimal checks);
  * the orbit difference is *entirely* explained by that quantisation: OMM elements with
    only those three values replaced by the TLE's reproduce the TLE orbit to 1e-9 km;
  * TLE quantisation costs metres, far below SGP4's own ~1 km error.

Objects with catalogue numbers above 99 999 exist only in the OMM file, because the TLE
format cannot carry them.
"""

from __future__ import annotations

import json
import math
from decimal import ROUND_DOWN, Decimal
from pathlib import Path

import astrovision_engine as av
import pytest

DATA = Path(__file__).resolve().parents[1] / "data" / "celestrak"
JSON_FILE = DATA / "stations-2026-11-28.json"
TLE_FILE = DATA / "stations-2026-11-28.tle"


def load_omm_records() -> list[dict[str, str]]:
    """Decode the JSON container keeping every value as its original text."""
    raw = json.loads(JSON_FILE.read_text(encoding="utf-8"), parse_float=str, parse_int=str)
    return [{k: str(v) for k, v in record.items()} for record in raw]


def load_tles() -> dict[int, tuple[str, str, str]]:
    lines = [line.rstrip("\r\n") for line in TLE_FILE.read_text(encoding="ascii").splitlines()]
    out = {}
    for i in range(0, len(lines), 3):
        name, l1, l2 = lines[i].strip(), lines[i + 1], lines[i + 2]
        out[av.parse_tle(l1, l2).catalog_number] = (name, l1, l2)
    return out


OMM = {int(r["NORAD_CAT_ID"]): r for r in load_omm_records()}
TLE = load_tles()


def test_fixture_contents() -> None:
    assert len(OMM) == 18
    assert len(TLE) == 13
    assert set(TLE) <= set(OMM)
    # Exactly the objects TLEs cannot represent are missing from the TLE file.
    assert set(OMM) - set(TLE) == {n for n in OMM if n > 99_999}
    assert set(OMM) - set(TLE) == {100057, 100712, 100882, 101457, 101512}


def tle_exponential_text(field: str) -> Decimal:
    """Exact decimal value of a TLE exponential field such as ' 56868-4' (0.56868e-4)."""
    sign = "-" if field[0] == "-" else ""
    return Decimal(f"{sign}0.{field[1:6]}E{field[6:8]}")


def half_unit_of_5th_significant_digit(x: Decimal) -> Decimal:
    if x == 0:
        return Decimal(0)
    return Decimal(5) * Decimal(10) ** (x.adjusted() - 5)


@pytest.mark.parametrize("catnum", sorted(set(TLE)))
def test_fields_within_tle_precision_are_identical(catnum: int) -> None:
    _, l1, l2 = TLE[catnum]
    tle = av.parse_tle(l1, l2)
    omm = av.parse_omm(OMM[catnum])

    assert omm.catalog_number == tle.catalog_number
    assert omm.international_designator == tle.international_designator
    assert omm.classification == tle.classification
    assert omm.element_set_number == tle.element_set_number
    assert omm.ephemeris_type == tle.ephemeris_type
    for field in (
        "mean_motion_rev_per_day",
        "inclination_deg",
        "raan_deg",
        "arg_perigee_deg",
        "mean_anomaly_deg",
        "mean_motion_dot",
    ):
        assert getattr(omm, field) == getattr(tle, field), field
    assert omm.epoch.whole == tle.epoch.whole
    assert abs(omm.epoch.fraction - tle.epoch.fraction) <= 2 * math.ulp(tle.epoch.fraction)


@pytest.mark.parametrize("catnum", sorted(set(TLE)))
def test_tle_quantisation_rules(catnum: int) -> None:
    _, l1, l2 = TLE[catnum]
    omm = OMM[catnum]
    # Eccentricity: truncated (not rounded) to the TLE's 7 decimals.
    ecc_omm = Decimal(omm["ECCENTRICITY"])
    assert Decimal("0." + l2[26:33]) == ecc_omm.quantize(Decimal("1e-7"), rounding=ROUND_DOWN)
    # B* and n̈/6: rounded to 5 significant digits.
    for key, field in (("BSTAR", l1[53:61]), ("MEAN_MOTION_DDOT", l1[44:52])):
        exact = Decimal(omm[key])
        assert abs(tle_exponential_text(field) - exact) <= half_unit_of_5th_significant_digit(
            exact
        ), key


def omm_with_tle_precision(catnum: int) -> dict[str, str]:
    """The OMM record with exactly the TLE-quantised fields replaced by the TLE's values."""
    _, l1, l2 = TLE[catnum]
    tle = av.parse_tle(l1, l2)
    fields = dict(OMM[catnum])
    # repr() of a double round-trips exactly through a correctly rounded parser.
    fields["ECCENTRICITY"] = repr(tle.eccentricity)
    fields["BSTAR"] = repr(tle.bstar)
    fields["MEAN_MOTION_DDOT"] = repr(tle.mean_motion_ddot)
    return fields


def max_separation_km(a: av.Sgp4Propagator, b: av.Sgp4Propagator) -> float:
    worst = 0.0
    for k in range(-30, 31):
        t = k * 144.0  # ±3 days in 2.4 h steps
        sa, sb = a.propagate_minutes(t), b.propagate_minutes(t)
        assert sa.ok and sb.ok
        worst = max(worst, math.dist(sa.position_teme_km, sb.position_teme_km))
    return worst


@pytest.mark.parametrize("catnum", sorted(set(TLE)))
def test_orbit_difference_is_entirely_tle_quantisation(catnum: int) -> None:
    _, l1, l2 = TLE[catnum]
    from_tle = av.Sgp4Propagator(av.parse_tle(l1, l2))
    from_quantised_omm = av.Sgp4Propagator(av.parse_omm(omm_with_tle_precision(catnum)))
    # Only the epoch's ulp-level difference remains: ~1e-17 day × 7.7 km/s ≈ 1e-11 km.
    assert max_separation_km(from_tle, from_quantised_omm) <= 1e-9


@pytest.mark.parametrize("catnum", sorted(set(TLE)))
def test_tle_quantisation_costs_metres_not_kilometres(catnum: int) -> None:
    _, l1, l2 = TLE[catnum]
    separation = max_separation_km(
        av.Sgp4Propagator(av.parse_tle(l1, l2)), av.Sgp4Propagator(av.parse_omm(OMM[catnum]))
    )
    # Truncating e by < 1e-7 shifts r by < a·1e-7 ≈ 0.7 m; B* rounding adds slowly growing
    # along-track drift. Over ±3 days this must stay far below SGP4's ~1 km error.
    assert separation < 0.05  # 50 m


def test_revolution_number_differs_only_by_tle_field_width() -> None:
    """REV_AT_EPOCH is unbounded in OMM; the TLE stores only its last five digits."""
    for catnum in TLE:
        _, l1, l2 = TLE[catnum]
        assert (
            av.parse_omm(OMM[catnum]).revolution_number % 100_000
            == av.parse_tle(l1, l2).revolution_number
        )


@pytest.mark.parametrize("catnum", sorted(n for n in OMM if n > 99_999))
def test_omm_only_objects_parse_and_propagate(catnum: int) -> None:
    el = av.parse_omm(OMM[catnum])
    assert el.catalog_number == catnum
    sample = av.Sgp4Propagator(el).propagate_minutes(0.0)
    assert sample.ok
    # Crewed/cargo vehicles near the stations: radius between 6600 and 6900 km.
    assert 6600.0 < math.hypot(*sample.position_teme_km) < 6900.0


def test_json_values_reach_the_engine_as_original_text() -> None:
    """parse_float=str keeps '9.0938e-5' rather than a re-printed float."""
    assert OMM[25544]["BSTAR"] == "9.0938e-5"
    assert OMM[25544]["EPOCH"] == "2026-11-28T00:58:03.424224"
