from __future__ import annotations

from datetime import UTC, datetime, timedelta

import numpy as np
import pytest
from astrovision_api.domain.freshness import classify, classify_many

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


def test_classify_many_equals_classify() -> None:
    """The vectorised version shares the thresholds and must agree case by case."""
    offsets = [0.0, 2.999, 3.0, 3.001, 7.0, 7.001, 13.9, 14.0, 14.001, 29.9, 30.0, 31.0, -3.5, -20]
    epochs = [EPOCH - timedelta(days=d) for d in offsets for _ in (0, 1)]
    deep = [flag for _ in offsets for flag in (False, True)]
    epoch_ns = np.array(
        [int((e - datetime(1970, 1, 1, tzinfo=UTC)).total_seconds()) * 10**9 for e in epochs],
        dtype=np.int64,
    )
    got = classify_many(epoch_ns, np.array(deep), EPOCH)
    expected = [classify(e, EPOCH, d).freshness for e, d in zip(epochs, deep, strict=True)]
    assert got == expected


def test_naive_datetimes_rejected() -> None:
    with pytest.raises(ValueError, match="timezone-aware"):
        classify(EPOCH, datetime(2026, 11, 29), False)  # noqa: DTZ001
