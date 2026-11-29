"""FastAPI dependencies resolved from application state (set up in main.create_app)."""

from __future__ import annotations

from collections.abc import Iterator
from typing import Annotated

from fastapi import Depends, Request
from sqlalchemy.orm import Session, sessionmaker

from ..clock import Clock
from ..config import Settings
from ..services.propagation import PropagatorCache


def get_settings(request: Request) -> Settings:
    settings: Settings = request.app.state.settings
    return settings


def get_clock(request: Request) -> Clock:
    clock: Clock = request.app.state.clock
    return clock


def get_cache(request: Request) -> PropagatorCache:
    cache: PropagatorCache = request.app.state.propagators
    return cache


def get_session(request: Request) -> Iterator[Session]:
    factory: sessionmaker[Session] = request.app.state.session_factory
    with factory() as session:
        yield session


SettingsDep = Annotated[Settings, Depends(get_settings)]
ClockDep = Annotated[Clock, Depends(get_clock)]
CacheDep = Annotated[PropagatorCache, Depends(get_cache)]
SessionDep = Annotated[Session, Depends(get_session)]
