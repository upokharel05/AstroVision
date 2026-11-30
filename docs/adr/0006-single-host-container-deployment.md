# ADR 0006: Single-host container deployment

**Status:** accepted (Phase 6)

## Context
AstroVision serves a public, read-only catalogue (~17 000 objects) that changes every 2 hours,
from one SQLite database. The API holds a per-process catalogue cache and does CPU-bound work
in the C++ engine. Ingestion must respect CelesTrak's rate limit, which is enforced from the
fetch log in the database.

## Decision
Three containers from two images, on one host, sharing one named volume:

| Service | Image | Role |
|---|---|---|
| `web` | `astrovision-web` (nginx) | serves the built console; reverse-proxies `/api` to `api`; the only published port |
| `api` | `astrovision-api` | `uvicorn` with `WEB_CONCURRENCY` workers; reads the database |
| `ingest` | `astrovision-api` | `astrovision schedule`: the single writer and the only process that talks to CelesTrak |

- **Same origin.** The browser loads the console and the API from one origin, so CORS is
  disabled in production (`ASTROVISION_CORS_ORIGINS=[]`) and the CSP can be `connect-src 'self'`.
- **Ingestion out of the API process.** API workers can be scaled without racing for the
  same fetch, and an ingest (~4 s of CPU for the full catalogue) never competes with requests
  in the same process. The API sees new data through the catalogue version query; no
  signal between processes is needed.
- **SQLite in WAL mode on a local volume.** One writer, many readers, on one host: this is
  the case SQLite handles well. The online backup API gives consistent backups while running.
- **Hardened by default.** Non-root users, read-only root filesystems, all capabilities
  dropped, `no-new-privileges`, and the console bound to 127.0.0.1 until a TLS proxy is put
  in front.

## Consequences
- Horizontal scaling across hosts would need a shared database (PostgreSQL: SQLAlchemy keeps
  this a configuration change plus migrations) and a lock or leader election for the ingester.
  Not needed at this scale: two API workers serve `/positions` in ~0.1 s.
- TLS, authentication and public exposure are the job of the proxy in front (operations.md).
