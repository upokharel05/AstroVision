# syntax=docker/dockerfile:1
#
# AstroVision console: the built React/Cesium app served by nginx, which also proxies /api to
# the API container, so the browser sees a single origin.
#
# Build from the repository root:  docker build -f docker/web.Dockerfile -t astrovision-web .

ARG NODE_IMAGE=node:22-bookworm-slim
ARG NGINX_IMAGE=nginxinc/nginx-unprivileged:1.28-alpine

FROM ${NODE_IMAGE} AS build
WORKDIR /src/frontend
COPY frontend/package.json frontend/package-lock.json ./
RUN --mount=type=cache,target=/root/.npm npm ci --no-audit --no-fund
COPY frontend/ ./
# Same gate as CI: types, lint and unit tests must pass before the bundle is built.
RUN npm run lint && npm test && npm run build

FROM ${NGINX_IMAGE} AS runtime
LABEL org.opencontainers.image.title="astrovision-web" \
      org.opencontainers.image.description="AstroVision operations console (static) and API reverse proxy" \
      org.opencontainers.image.source="https://github.com/upokharel05/AstroVision"
# Rendered by the image's entrypoint (envsubst) into /etc/nginx/conf.d/default.conf at start.
COPY docker/nginx/security-headers.conf /etc/nginx/snippets/security-headers.conf
COPY docker/nginx/default.conf.template /etc/nginx/templates/default.conf.template
COPY --from=build /src/frontend/dist /usr/share/nginx/html
ENV ASTROVISION_API_UPSTREAM=api:8000 \
    NGINX_ENVSUBST_FILTER=^ASTROVISION_
EXPOSE 8080
