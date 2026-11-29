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
from datetime import datetime
from typing import Literal

Freshness = Literal["current", "aging", "stale"]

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
    current, aging = _THRESHOLDS_DAYS[deep_space]
    span = abs(age_days)
    freshness: Freshness = "current" if span <= current else "aging" if span <= aging else "stale"
    return ElementAge(age_days=age_days, freshness=freshness)
