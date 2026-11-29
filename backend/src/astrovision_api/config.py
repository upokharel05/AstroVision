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

    # ---- Storage --------------------------------------------------------------------------
    database_url: str = Field(
        default="sqlite:///data/astrovision.sqlite3",
        description="SQLAlchemy URL. The default is a SQLite file relative to the working dir.",
    )

    # ---- Ingestion ------------------------------------------------------------------------
    celestrak_base_url: str = "https://celestrak.org/NORAD/elements/gp.php"
    celestrak_user_agent: str = "AstroVision/0.1 (satellite tracking; GP data client)"
    ingest_groups: list[str] = Field(
        default_factory=lambda: ["stations"],
        description="CelesTrak GP groups to ingest (e.g. stations, visual, active).",
    )
    ingest_min_interval_s: float = Field(
        default=7200.0,
        ge=7200.0,
        description=(
            "Minimum time between fetches of the same group. CelesTrak updates GP data about "
            "every 2 h and blocks clients that poll faster, so this cannot be set lower."
        ),
    )
    ingest_error_backoff_s: float = Field(
        default=900.0,
        ge=300.0,
        description="Minimum wait after a failed fetch of a group, so errors are not retried "
        "in a tight loop (which is what gets clients blocked).",
    )
    scheduler_enabled: bool = Field(
        default=False, description="Run periodic ingestion inside the API process."
    )
    http_timeout_s: float = Field(default=30.0, gt=0.0)
    max_response_bytes: int = Field(
        default=64 * 1024 * 1024,
        gt=0,
        description="Refuse provider responses larger than this (the full catalogue is ~10 MB).",
    )
    max_future_epoch_s: float = Field(
        default=86400.0,
        ge=0.0,
        description="Reject element sets whose epoch is further than this after fetch time.",
    )

    # ---- Computation limits ---------------------------------------------------------------
    max_ground_track_points: int = Field(default=10_000, gt=0)
    max_ground_track_span_s: float = Field(default=7 * 86400.0, gt=0.0)
    max_pass_window_days: float = Field(default=10.0, gt=0.0, le=31.0)
