from __future__ import annotations

from collections.abc import Iterator

import pytest
from astrovision_api.config import Settings
from astrovision_api.main import create_app
from fastapi.testclient import TestClient


@pytest.fixture
def settings() -> Settings:
    return Settings(environment="test", log_level="DEBUG", log_json=True)


@pytest.fixture
def client(settings: Settings) -> Iterator[TestClient]:
    with TestClient(create_app(settings)) as c:
        yield c
