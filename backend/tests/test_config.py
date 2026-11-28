from __future__ import annotations

import pytest
from astrovision_api.config import Settings
from pydantic import ValidationError


def test_environment_variables_override_defaults(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setenv("ASTROVISION_LOG_LEVEL", "WARNING")
    monkeypatch.setenv("ASTROVISION_LOG_JSON", "true")
    monkeypatch.setenv("ASTROVISION_CORS_ORIGINS", '["https://console.example"]')
    s = Settings(_env_file=None)
    assert s.log_level == "WARNING"
    assert s.log_json is True
    assert s.cors_origins == ["https://console.example"]


def test_invalid_setting_fails_fast(monkeypatch: pytest.MonkeyPatch) -> None:
    monkeypatch.setenv("ASTROVISION_LOG_LEVEL", "LOUD")
    with pytest.raises(ValidationError):
        Settings(_env_file=None)
