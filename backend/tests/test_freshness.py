from __future__ import annotations

from datetime import UTC, datetime, timedelta

import pytest
from astrovision_api.domain.freshness import classify

EPOCH = datetime(2026, 11, 28, tzinfo=UTC)


@pytest.mark.parametrize(
    ("days", "deep_space", "expected"),
    [
        (0.0, False, "current"),
        (3.0, False, "current"),
        (3.01, False, "aging"),
        (14.0, False, "aging"),
        (14.01, False, "stale"),
        (-5.0, False, "aging"),  # evaluating before the epoch degrades too
        (7.0, True, "current"),
        (7.01, True, "aging"),
        (30.0, True, "aging"),
        (30.01, True, "stale"),
    ],
)
def test_thresholds(days: float, deep_space: bool, expected: str) -> None:
    age = classify(EPOCH, EPOCH + timedelta(days=days), deep_space)
    assert age.freshness == expected
    assert age.age_days == pytest.approx(days)


def test_naive_datetimes_rejected() -> None:
    with pytest.raises(ValueError, match="timezone-aware"):
        classify(EPOCH, datetime(2026, 11, 29), False)  # noqa: DTZ001
