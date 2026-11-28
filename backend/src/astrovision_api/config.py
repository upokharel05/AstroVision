"""Service configuration, loaded from environment variables prefixed ``ASTROVISION_``."""

from __future__ import annotations

from typing import Literal

from pydantic import Field
from pydantic_settings import BaseSettings, SettingsConfigDict


class Settings(BaseSettings):
    """Runtime settings. Validated at startup, so a bad configuration fails fast."""

    model_config = SettingsConfigDict(env_prefix="ASTROVISION_", env_file=".env", extra="ignore")

    environment: Literal["development", "test", "production"] = "development"
    log_level: Literal["DEBUG", "INFO", "WARNING", "ERROR"] = "INFO"
    log_json: bool = Field(
        default=False, description="Emit JSON log lines (use in production / containers)."
    )
    cors_origins: list[str] = Field(
        default_factory=lambda: ["http://localhost:5173"],
        description="Origins allowed to call the API (the Vite dev server by default).",
    )
