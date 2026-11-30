# syntax=docker/dockerfile:1
#
# AstroVision API and ingestion worker: the FastAPI backend with the C++ engine compiled in.
# One image, two roles (see compose.yaml):
#   api     uvicorn --factory astrovision_api.main:create_app   (the default command)
#   ingest  astrovision schedule
#
# Build from the repository root:  docker build -f docker/api.Dockerfile -t astrovision-api .

ARG PYTHON_IMAGE=python:3.12-slim-bookworm
ARG UV_IMAGE=ghcr.io/astral-sh/uv:0.13.7

FROM ${UV_IMAGE} AS uv

# ---- build: compile the engine extension and install everything into /opt/venv -----------
FROM ${PYTHON_IMAGE} AS build
# g++ for the engine. CMake >= 3.28, Ninja and pybind11 come from PyPI through the engine's
# scikit-build-core build requirements (Debian's CMake is too old).
RUN apt-get update \
 && apt-get install -y --no-install-recommends g++ \
 && rm -rf /var/lib/apt/lists/*
COPY --from=uv /uv /usr/local/bin/uv
ENV UV_COMPILE_BYTECODE=1 \
    UV_LINK_MODE=copy \
    UV_PYTHON_DOWNLOADS=never \
    UV_PROJECT_ENVIRONMENT=/opt/venv
WORKDIR /src

# Third-party dependencies first (a layer that only changes with uv.lock).
COPY pyproject.toml uv.lock .python-version ./
COPY engine/pyproject.toml engine/
COPY backend/pyproject.toml backend/
RUN --mount=type=cache,target=/root/.cache/uv \
    uv sync --locked --no-dev --no-install-workspace --package astrovision-api

# Then the engine and backend themselves, installed as regular (non-editable) packages, so
# the runtime image needs /opt/venv only, not the source tree.
COPY engine/ engine/
COPY backend/ backend/
RUN --mount=type=cache,target=/root/.cache/uv \
    uv sync --locked --no-dev --no-editable --package astrovision-api

# The build must produce an engine that passes its own correctness self-check.
RUN /opt/venv/bin/python -c "import astrovision_engine as e, math; \
jd = e.to_julian_date(__import__('datetime').datetime(2000, 1, 1, 12, tzinfo=__import__('datetime').UTC)); \
assert jd.value == 2451545.0 and abs(e.gmst_iau82(jd) - math.radians(280.46061837504)) < 1e-9; \
print('engine', e.__version__, 'self-check pass')"

# ---- runtime ------------------------------------------------------------------------------
FROM ${PYTHON_IMAGE} AS runtime
LABEL org.opencontainers.image.title="astrovision-api" \
      org.opencontainers.image.description="AstroVision REST API and ingestion worker (SGP4 engine in C++)" \
      org.opencontainers.image.source="https://github.com/upokharel05/AstroVision"

RUN groupadd --gid 10001 astrovision \
 && useradd --uid 10001 --gid astrovision --no-create-home --shell /usr/sbin/nologin astrovision \
 && mkdir -p /data /app \
 && chown astrovision:astrovision /data

COPY --from=build /opt/venv /opt/venv
# The vendored SGP4 is compiled into the engine; its license and provenance travel with it.
COPY engine/third_party/vallado_sgp4/LICENSE.txt engine/third_party/vallado_sgp4/PROVENANCE.md \
     /usr/share/doc/astrovision/vallado_sgp4/

ENV PATH=/opt/venv/bin:$PATH \
    PYTHONUNBUFFERED=1 \
    PYTHONDONTWRITEBYTECODE=1 \
    ASTROVISION_ENVIRONMENT=production \
    ASTROVISION_LOG_JSON=true \
    ASTROVISION_DATABASE_URL=sqlite:////data/astrovision.sqlite3 \
    ASTROVISION_CORS_ORIGINS=[] \
    WEB_CONCURRENCY=1

# Settings also read ./.env; /app is empty, so only the environment configures the service.
WORKDIR /app
USER astrovision
VOLUME ["/data"]
EXPOSE 8000

# --proxy-headers: client addresses come from the reverse proxy's X-Forwarded-For. The API is
# reachable only on the internal network (compose.yaml), so every peer is the proxy.
# WEB_CONCURRENCY sets the number of worker processes (each holds its own catalogue cache).
CMD ["uvicorn", "--factory", "astrovision_api.main:create_app", \
     "--host", "0.0.0.0", "--port", "8000", \
     "--proxy-headers", "--forwarded-allow-ips", "*", \
     "--no-server-header", "--no-access-log", "--timeout-graceful-shutdown", "20"]
