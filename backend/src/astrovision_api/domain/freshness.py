"""Freshness of orbital elements at the time they are used.

SGP4 accuracy degrades with the distance in time between the element epoch and the
evaluation time, in either direction. Typical figures for LEO are ~1 km at epoch, growing by
roughly 1-3 km per day, driven mostly by drag-model error. Deep-space orbits (period ≥ 225 min)
feel little or no drag and degrade more slowly.

Initial thresholds, to be tuned once AstroVision tracks its own prediction residuals:

    regime       current      aging         stale
    near-Earth   ≤ 3 days     ≤ 14 days     > 14 days
    deep space   ≤ 7 days     ≤ 30 days     > 30 days

Every API response that uses elements reports the age and the class, so stale elements are
never presented as current.
"""

from __future__ import annotations

from dataclasses import dataclass
from datetime import UTC, datetime
from typing import Literal, cast

import numpy as np
import numpy.typing as npt

Freshness = Literal["current", "aging", "stale"]

_UNIX_EPOCH = datetime(1970, 1, 1, tzinfo=UTC)

_THRESHOLDS_DAYS: dict[bool, tuple[float, float]] = {
    False: (3.0, 14.0),  # near-Earth
    True: (7.0, 30.0),  # deep space
}


@dataclass(frozen=True, slots=True)
class ElementAge:
    age_days: float  # signed: negative when evaluating before the epoch
    freshness: Freshness


def classify(epoch: datetime, evaluated_at: datetime, deep_space: bool) -> ElementAge:
    """Age of an element set at `evaluated_at`, and its freshness class."""
    if epoch.tzinfo is None or evaluated_at.tzinfo is None:
        raise ValueError("epoch and evaluation time must be timezone-aware")
    age_days = (evaluated_at - epoch).total_seconds() / 86400.0
    return ElementAge(age_days=age_days, freshness=_class(abs(age_days), deep_space))


def _class(span_days: float, deep_space: bool) -> Freshness:
    current, aging = _THRESHOLDS_DAYS[deep_space]
    return "current" if span_days <= current else "aging" if span_days <= aging else "stale"


def classify_many(
    epoch_unix_ns: npt.NDArray[np.int64], deep_space: npt.NDArray[np.bool_], evaluated_at: datetime
) -> list[Freshness]:
    """classify() for many element sets at once (same thresholds, same results)."""
    if evaluated_at.tzinfo is None:
        raise ValueError("evaluation time must be timezone-aware")
    delta = evaluated_at - _UNIX_EPOCH  # exact integer arithmetic, no float timestamps
    now_ns = (delta.days * 86_400 + delta.seconds) * 1_000_000_000 + delta.microseconds * 1_000
    span = np.abs((now_ns - epoch_unix_ns).astype(np.float64)) / 86400e9
    limits = {flag: np.asarray(v) for flag, v in _THRESHOLDS_DAYS.items()}
    current = np.where(deep_space, limits[True][0], limits[False][0])
    aging = np.where(deep_space, limits[True][1], limits[False][1])
    labels = np.where(span <= current, "current", np.where(span <= aging, "aging", "stale"))
    return [cast(Freshness, x) for x in labels.tolist()]
