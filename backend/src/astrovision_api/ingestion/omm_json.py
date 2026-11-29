"""Decoding of the OMM JSON *container*.

Only the container is decoded here. Each record becomes a CCSDS keyword → value-text mapping
and is handed to the engine's parse_omm(), which does all numeric parsing and validation.
Numbers are kept as their original decimal text (parse_float=str, parse_int=str), so nothing
is rounded before the engine sees it.
"""

from __future__ import annotations

import json
from typing import Any

OmmRecord = dict[str, str]


class OmmDecodeError(ValueError):
    """The payload is not a JSON array of OMM objects."""


def _as_text(key: str, value: Any) -> str:
    if isinstance(value, str):
        return value
    if value is None:
        return ""
    raise OmmDecodeError(f"OMM keyword {key} has unsupported JSON type {type(value).__name__}")


def decode_omm_json(content: bytes) -> list[OmmRecord]:
    """Decode a JSON array of OMM records into keyword → text mappings.

    Raises:
        OmmDecodeError: if the payload is not valid JSON, is not an array of objects, or
            contains nested values (OMM records are flat).
    """
    try:
        data = json.loads(content.decode("utf-8"), parse_float=str, parse_int=str)
    except (UnicodeDecodeError, json.JSONDecodeError) as exc:
        raise OmmDecodeError(f"invalid OMM JSON: {exc}") from exc
    if not isinstance(data, list):
        raise OmmDecodeError("OMM JSON must be an array of records")
    records: list[OmmRecord] = []
    for index, item in enumerate(data):
        if not isinstance(item, dict):
            raise OmmDecodeError(f"OMM record {index} is not an object")
        # With parse_float/parse_int=str, numbers arrive as text. What's left (true/false,
        # nested objects/arrays) is not a CCSDS value, and _as_text refuses it rather than
        # stringifying it.
        records.append({str(k): _as_text(str(k), v) for k, v in item.items()})
    return records


def canonical_json(record: OmmRecord) -> str:
    """Deterministic serialisation used for storage and the content hash."""
    return json.dumps(record, sort_keys=True, separators=(",", ":"), ensure_ascii=False)
