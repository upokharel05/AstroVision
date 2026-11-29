from __future__ import annotations

import pytest
from astrovision_api.ingestion.omm_json import OmmDecodeError, canonical_json, decode_omm_json

from .conftest import FIXTURE_JSON


def test_fixture_decodes_with_values_as_original_text() -> None:
    records = decode_omm_json(FIXTURE_JSON.read_bytes())
    assert len(records) == 18
    iss = next(r for r in records if r["NORAD_CAT_ID"] == "25544")
    assert iss["BSTAR"] == "9.0938e-5"  # not a re-printed float
    assert iss["MEAN_MOTION_DDOT"] == "0"
    assert all(isinstance(v, str) for r in records for v in r.values())


def test_null_becomes_empty_text() -> None:
    assert decode_omm_json(b'[{"OBJECT_ID": null}]') == [{"OBJECT_ID": ""}]


@pytest.mark.parametrize(
    ("payload", "message"),
    [
        (b"No GP data found", "invalid OMM JSON"),
        (b'{"NORAD_CAT_ID": 1}', "must be an array"),
        (b"[1, 2]", "not an object"),
        (b'[{"NORAD_CAT_ID": [1]}]', "unsupported JSON type list"),
        (b'[{"NORAD_CAT_ID": {"x": 1}}]', "unsupported JSON type dict"),
        (b'[{"DECAYED": true}]', "unsupported JSON type bool"),
        (b"\xff\xfe", "invalid OMM JSON"),
    ],
)
def test_rejects_malformed_payloads(payload: bytes, message: str) -> None:
    with pytest.raises(OmmDecodeError, match=message):
        decode_omm_json(payload)


def test_canonical_json_is_order_independent() -> None:
    assert canonical_json({"B": "2", "A": "1"}) == canonical_json({"A": "1", "B": "2"})
    assert canonical_json({"A": "1"}) == '{"A":"1"}'
