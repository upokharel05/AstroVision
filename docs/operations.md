# Deployment and operations (Phase 6)

Files: `compose.yaml`, `docker/api.Dockerfile`, `docker/web.Dockerfile`, `docker/nginx/`,
`.env.example`. Design rationale: `docs/adr/0006-single-host-container-deployment.md`.

## 1. Topology

```
browser ──► web  (nginx, :8080, the only published port)
              ├─ /            built console (static, Cesium runtime files, offline imagery)
              └─ /api/  ────► api     (uvicorn, WEB_CONCURRENCY workers, :8000, internal only)
                                │ reads
                                ▼
                     volume astrovision-data:/data/astrovision.sqlite3 (SQLite, WAL)
                                ▲ writes
                             ingest  (astrovision schedule) ───► celestrak.org (≤ 1 fetch/group/2 h)
```

`api` and `ingest` run the same image with different commands. There must be **exactly one**
ingester per database: it owns the CelesTrak rate limit. Never scale it.

## 2. Quick start

```sh
cp .env.example .env               # optional: change groups, port, workers
docker compose up -d --build       # first build ~1 min on a desktop (compiles the C++ engine)
docker compose ps                  # api and web become "healthy"
open http://localhost:8080
```

On first start the ingester fetches every configured group straight away (the full `active`
catalogue takes ~4 s including the download), then sleeps until a group is due again.

**What the images check while they build:**
- The web image runs the frontend lint and unit tests before bundling.
- The API image runs the engine self-check (J2000 Julian date and GMST) on the binary it just
  compiled.

## 3. Configuration

**Compose-level variables** (from `.env` or the shell):

| Variable | Default | Meaning |
|---|---|---|
| `ASTROVISION_BIND` | `127.0.0.1` | interface the console is published on |
| `ASTROVISION_PORT` | `8080` | published port |
| `ASTROVISION_TAG` | `latest` | tag of both images |
| `ASTROVISION_API_WORKERS` | `2` | uvicorn worker processes (about 150 MiB each with the full catalogue) |
| `ASTROVISION_INGEST_GROUPS` | `["active","visual","stations"]` | CelesTrak groups to keep current |
| `ASTROVISION_CELESTRAK_USER_AGENT` | `AstroVision/0.1 (…)` | identify your deployment to CelesTrak |
| `ASTROVISION_LOG_LEVEL` | `INFO` | `DEBUG`, `INFO`, `WARNING`, `ERROR` |

**Service settings.** Every field of `backend/src/astrovision_api/config.py` can be set as
`ASTROVISION_<FIELD>`. Values are validated at start-up, so a bad value stops the container
with the reason in its log instead of running misconfigured.

The image sets these production defaults:
- `ASTROVISION_ENVIRONMENT=production`
- `ASTROVISION_LOG_JSON=true`
- `ASTROVISION_DATABASE_URL=sqlite:////data/astrovision.sqlite3`
- `ASTROVISION_CORS_ORIGINS=[]` (same origin through nginx, so no CORS)

Some limits can't be configured below a floor:
- `ingest_min_interval_s` ≥ 7200 (CelesTrak's update cadence).
- `ingest_error_backoff_s` ≥ 300.

## 4. Security model

**Containers:**
- Non-root (API uid 10001, nginx uid 101).
- Read-only root filesystems; only `/data` (volume) and tmpfs mounts are writable.
- All Linux capabilities dropped, plus `no-new-privileges`.
- Log rotation: 5 × 10 MB per container.

**Network:**
- Only `web` publishes a port, on 127.0.0.1 by default. `api` is reachable only on the compose
  network, which is why uvicorn trusts `X-Forwarded-For` from any peer.

**nginx:**
- **The API is read-only.** Any method other than GET/HEAD gets 403. Request bodies are capped
  at 16 KB.
- **Rate limit.** Each client IP gets 20 requests/s with a burst of 40; beyond that, 429. The
  console needs a few requests per second.
- **Security headers:**
  - `X-Content-Type-Options: nosniff`
  - `Referrer-Policy: no-referrer`
  - `X-Frame-Options: DENY`
  - `Cross-Origin-Opener-Policy: same-origin`
  - `Permissions-Policy`: geolocation for this origin only; camera, microphone, payment and
    USB off.
- **Content-Security-Policy:** everything comes from `'self'`. Two allowances are needed, each
  checked in a real browser:
  - `'wasm-unsafe-eval'`: Cesium compiles WebAssembly modules. This allows WebAssembly
    compilation only, never JavaScript `eval`.
  - `style-src 'unsafe-inline'`: Cesium positions its canvas and credits with inline styles.
    Scripts stay strictly `'self'`: no inline script, no `eval`.

  Two changes were needed to reach this policy:
  - **The console uses `CesiumWidget`, not `Viewer`.** Viewer bundles Knockout, which runs
    `eval` at load time and so breaks under a strict policy.
  - **Zod runs in `jitless` mode.**

  The headless-browser run against the stack records 0 CSP violations.

**Not included, and needed before exposing AstroVision on the internet:**
- **TLS.** Terminate it in a reverse proxy or load balancer in front of `web` (Caddy, Traefik,
  a cloud LB), and set HSTS there.
- **Real client IPs.** Behind that proxy, configure nginx `real_ip` (`set_real_ip_from`,
  `real_ip_header`) so the rate limit applies per end client and not per proxy.
- **Authentication.** There is none. The data is public and the API read-only, but each
  request costs CPU. Add authentication or tighter limits at the proxy if the audience isn't
  trusted.

## 5. Health, monitoring and logs

| Probe | Meaning |
|---|---|
| `GET /healthz` (nginx) | nginx is serving. Used by the `web` container health check |
| `GET /api/v1/health` | The API answers. The engine self-check gives the exact known answer, and the database answers `SELECT 1`. Returns 503 with `status: "degraded"` and the failing part otherwise. Used by the `api` health check |
| `GET /api/v1/catalog/status` | Data freshness: satellites by freshness class, and the latest fetch per group with its outcome and counts |

Health deliberately **does not** fail on old data: restarting the API cannot make elements
fresher. Watch data age separately. Suggested alerts:
- **Stalled ingestion:** no `success` for a group in `latest_fetches` for more than 6 h (three
  missed cycles).
- **Ageing catalogue:** `freshness_counts.stale` grows steadily.
- **Degraded service:** `/api/v1/health` is not 200.

**Logs.** All containers write JSON lines to stdout (`docker compose logs -f <service>`). A
request carries the same `request_id` through nginx and the API. nginx keeps a caller's
`X-Request-ID`, or uses its own, and the API echoes it back.

| Event (`event` field) | Service | Meaning |
|---|---|---|
| `request` | api | One per request: method, path, status, `duration_ms` |
| `scheduled_ingest` | ingest | One per group per round: `outcome` (`success` / `skipped` / `error`), accepted, new, rejected |
| `scheduler_sleeping` | ingest | Seconds until the next group is due |
| `ingest_fetch_failed` | ingest | CelesTrak unreachable, HTTP error or bad payload. Retried after the 15 min backoff |
| `omm_record_rejected` | ingest | One element set refused, with the reason. An occasional one is normal (see §9) |
| `engine_self_check_failed`, `database_check_failed` | api | Health is degraded. Investigate at once |
| `request_failed` | api | Unhandled exception, with traceback |

## 6. Ingestion operations

```sh
docker compose logs -f ingest                              # watch rounds
docker compose exec ingest astrovision status              # catalogue size, last fetch per group
docker compose exec ingest astrovision ingest active       # fetch now (rate limit still applies)
```

**Rate limit.**
- A group is not fetched within 2 h of a success, or within 15 min of a failure.
- The limit is read from the database, so it holds across restarts, `docker compose run`, and
  the manual command above.
- On restart the worker skips every group fetched recently and sleeps until the earliest is
  due. Verified: after a restart, all three groups were skipped with their exact
  `next_allowed_at`.

**Stopping.** SIGTERM (`docker compose stop`) is handled between groups and during the sleep:
- A fetch already in progress finishes first. `stop_grace_period` is 90 s.
- Each fetch is stored in a single transaction, so even a hard kill leaves no partial data.

**Offline or air-gapped import.** The file must be a CelesTrak `FORMAT=json` array. It goes
through the same engine validation as a live fetch and is recorded with provider `file`:

```sh
docker compose run --rm --no-deps -v "$PWD/elements:/import:ro" \
    api astrovision import /import/active.json --group active
```

## 7. Backup and restore

`astrovision backup` uses SQLite's online backup API:
- It produces a consistent snapshot while the API and ingester keep running. Copying the
  database file directly is **not** safe, because recent commits live in the `-wal` file.
- The copy is written under a temporary name and renamed only after `PRAGMA integrity_check`
  passes.
- It never overwrites an existing file.

```sh
# back up and copy out of the volume
docker compose exec api astrovision backup /data/backup-$(date -u +%Y%m%d).sqlite3
docker compose cp api:/data/backup-$(date -u +%Y%m%d).sqlite3 ./
docker compose exec api sh -c 'rm /data/backup-*.sqlite3'

# restore (stop writers first)
docker compose down
docker run --rm -v astrovision_astrovision-data:/data -v "$PWD:/backup:ro" \
    astrovision-api:latest sh -c \
    'rm -f /data/astrovision.sqlite3-wal /data/astrovision.sqlite3-shm &&
     cp /backup/backup-YYYYMMDD.sqlite3 /data/astrovision.sqlite3'
docker compose up -d
```

The restore runs in the API image, so the file belongs to the service user. The fetch log is
part of the backup, so the CelesTrak rate limit survives a restore. Verified: backup, copy
out and restore into a fresh volume returned all 17 051 element sets and the fetch history.

All data can also be rebuilt from CelesTrak: delete the volume and the ingester refetches. The
history of past element sets is lost that way, which is why backups exist.

## 8. Upgrades

```sh
docker compose exec api astrovision backup /data/pre-upgrade.sqlite3
git pull
docker compose up -d --build
```

Tables are created with `create_all`. Schema changes will need migrations (Alembic, planned
at the first change), so take a backup before every upgrade.

## 9. Troubleshooting

| Symptom | Cause / fix |
|---|---|
| `web` unhealthy; port 8080 gives an empty reply | The config template could not be rendered. `/etc/nginx/conf.d` must be a tmpfs writable by uid 101 (`compose.yaml` sets `uid=101`). See `docker compose logs web` |
| `/api/v1/health` returns 503 | The `engine` or `database` field names the failure. A database failure usually means the volume is full or not writable |
| First `/positions` after start takes ~1 s | Each API worker builds its catalogue snapshot on first use. Later requests take ~0.1 s |
| `scheduled_ingest outcome=error` | CelesTrak unreachable or answering with an error. The worker retries after 15 min; nothing to do unless it persists |
| `omm_record_rejected … implausibly far after fetch time` | CelesTrak occasionally publishes an element set with an epoch days in the future. It is refused (the limit is `ASTROVISION_MAX_FUTURE_EPOCH_S`, 1 day), and the previous element set stays current |
| HTTP 429 in the browser | The per-client rate limit. Several users behind one NAT or proxy share an IP; configure `real_ip` or raise the limit |

## 10. Measured (2026-11-30, Docker Desktop on WSL2, full catalogue)

| Item | Value |
|---|---|
| Image sizes | API 375 MB, web 99 MB |
| Memory | API 310 MiB (2 workers), ingester 62 MiB, nginx 19 MiB |
| Live ingest | `active` 16 924 of 16 925 accepted (1 future epoch refused); `visual`, `stations` |
| `/positions` (17 051 objects) through nginx | 0.09 s warm. Response 2.5 MB, 1.1 MB gzipped |
| Console end to end (headless Chromium) | 17 051 objects; sky panel; 17 ISS passes; 0 CSP violations, 0 failed requests, 0 console errors |
| Engine results in the Linux/GCC image vs Windows/MSVC fixtures | **bit-identical** (state, decay, ground track, positions, passes, sky) |

## 11. CI

The `containers` job builds both images, starts `api` and `web`, imports the committed
CelesTrak fixture (CI never contacts CelesTrak), and runs `scripts/smoke_test.py`:
- health, headers and the CSP, caching, the SPA fallback, the GET-only proxy, request IDs
  and gzip;
- every fixture-backed API result compared with the committed fixtures, to 1e-9 relative and
  1 ms.

It then takes a backup inside the read-only container and checks that every container stops
cleanly with exit code 0.

## 12. Without Docker

Run the same two processes under any supervisor (systemd, for example):
- `uvicorn --factory astrovision_api.main:create_app --host 127.0.0.1 --port 8000 --proxy-headers`
- `astrovision schedule`

Point both at the same `ASTROVISION_DATABASE_URL`, and serve `frontend/dist` with the nginx
configuration in `docker/nginx/`.
