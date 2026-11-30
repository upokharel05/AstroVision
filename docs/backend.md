# Backend: ingestion, storage and REST API (Phase 3)

Code: `backend/src/astrovision_api/`. All orbital mathematics happens in the C++ engine. The
backend fetches, validates, stores, and serves.

## 1. Data flow

```
CelesTrak gp.php?GROUP=…&FORMAT=json
   │  CelestrakProvider        HTTP only: timeout, size cap, HTTP / non-JSON errors → ProviderError
   ▼
FetchedElements (bytes + provenance)
   │  decode_omm_json          container only: values kept as original text (parse_float=str)
   ▼
[{CCSDS keyword: text}, …]
   │  engine.parse_omm         per record: syntax, units, header (SGP4/TEME/UTC), domain, SGP4-XP refused
   │  engine.Sgp4Propagator    SGP4 must also accept it at epoch; mean-orbit summary
   ▼
SQLite (one transaction per fetch): satellites, element_sets (raw record + provenance), fetch_log
   │  PropagatorCache          re-parses the stored text with the engine (one parser everywhere)
   ▼
REST API → state / ground track / look angles / positions, each labelled as calculated
```

## 2. Ingestion rules (`ingestion/service.py`)

| Rule | Behaviour |
|---|---|
| Rate limit | A group is not re-fetched within **2 h** of a successful fetch (`ingest_min_interval_s`, which can't be set below 7200), or within **15 min** of a failed one (`ingest_error_backoff_s`, minimum 300). The limit is read from `fetch_log`, so it survives restarts and applies across processes |
| Bad records | Parsed individually. A rejected record is counted, logged with its reason (`omm_record_rejected`), reported (first 100), and **never repaired or stored** |
| Implausible epoch | Rejected if more than `max_future_epoch_s` (1 day) after the fetch time |
| Duplicates | Identical records (by SHA-256 of the canonical keyword → text JSON) re-fetched later are counted as duplicates, not stored again |
| History | Every distinct element set is kept. The *current* set for a satellite is the latest epoch (ties go to the most recently stored) |
| Provenance | Each element set records provider, group, fetch time, fetch-log ID, and the exact received record with its hash. Each fetch records its payload hash and counts |
| Failures | HTTP errors, timeouts, plain-text answers ("No GP data found"), oversize bodies (64 MB cap) and undecodable JSON are all logged as `fetch_log.outcome = "error"` |

Run it:

```powershell
uv run astrovision ingest stations visual   # fetch now (rate limits still apply)
uv run astrovision schedule                 # keep ASTROVISION_INGEST_GROUPS current until stopped
uv run astrovision import file.json --group active   # local OMM JSON, same validation, provider "file"
uv run astrovision status                   # catalogue size and the last fetch per group
uv run astrovision backup copy.sqlite3      # consistent online copy, integrity-checked
```

`schedule` (`ingestion/scheduler.py`) runs one round over the groups, then sleeps until the
earliest group is due:
- 2 h after a success;
- 15 min after a failure;
- the exact `next_allowed_at` of a skipped group;

clamped to [60 s, 2 h]. SIGTERM is honoured between groups and during the sleep. A crash in one
group is reported as an error and the next group still runs. Deployments run exactly one
`schedule` process (`docs/operations.md`). For single-process development,
`ASTROVISION_SCHEDULER_ENABLED=true` runs the same loop inside the API.

## 3. Storage (`storage/models.py`)

| Table | Content |
|---|---|
| `satellites` | NORAD ID, name, COSPAR designator, first seen and last updated |
| `element_sets` | raw OMM record (canonical JSON text), SHA-256, provider/group/fetch time, plus indexed copies **computed by the engine**: epoch (also as exact Unix ns), element-set number, n, e, i, period, ā, perigee/apogee altitude, deep-space flag |
| `fetch_log` | every request, with outcome, error, payload hash and record counts |

All timestamps are timezone-aware UTC (`UtcDateTime` refuses naive values). SQLite uses WAL
mode, so readers don't block the ingester. Tables are created with `create_all`, and Alembic
will take over at the first schema change.

## 4. Freshness (`domain/freshness.py`)

Element age is measured **at the evaluation time**, in either direction from the epoch:

| Regime | current | aging | stale |
|---|---|---|---|
| near-Earth (period < 225 min) | ≤ 3 d | ≤ 14 d | > 14 d |
| deep space | ≤ 7 d | ≤ 30 d | > 30 d |

These are initial heuristics (LEO SGP4 error is ~1 km at epoch, growing by ~1–3 km/day,
mostly from drag; deep-space orbits degrade more slowly). They'll be tuned once AstroVision
measures its own prediction residuals. Every response that uses elements reports the age and
the class.

## 5. REST API (`/api/v1`)

| Endpoint | Purpose |
|---|---|
| `GET /health` | service and engine versions, the engine self-check and a database query; 503 if either fails |
| `GET /catalog/status` | number of satellites, freshness distribution, last fetch per group |
| `GET /satellites?q=&limit=&offset=&sort=` | search by name (case-insensitive substring), NORAD ID or designator prefix; `sort=norad_id`, `recently_fetched` or `epoch_desc` |
| `GET /satellites/{id}` | mean elements, SGP4 mean-orbit summary, provenance, raw OMM record |
| `GET /satellites/{id}/state?time=` | TEME and ITRF state, geodetic sub-satellite point |
| `GET /satellites/{id}/ground-track?start=&end=&step_s=` | sub-satellite track (default: one orbital period from now; at most 7 days and 10 000 points) |
| `GET /satellites/{id}/look-angles?lat=&lon=&height_m=&time=` | azimuth, geometric elevation, range, range-rate |
| `GET /positions?time=&limit=` | every current satellite's position, **columnar** (parallel arrays) for the globe, plus the objects SGP4 could not place |
| `GET /satellites/{id}/passes?lat=&lon=&height_m=&start=&days=&min_elevation_deg=&twilight_deg=` | passes over an observer (default 2 days, at most 10): rise, culmination and set (time, azimuth, elevation, range), window-edge flags, optical visibility window, Sun elevation at culmination; stops and reports if SGP4 fails. Method: `docs/math/observer.md` |
| `GET /sky?lat=&lon=&height_m=&time=&min_elevation_deg=&twilight_deg=` | every satellite above an observer's horizon, highest first, **columnar**, with sunlit and visible flags, the Sun's position and whether the observer is dark |

Conventions:
- **Times** are ISO 8601 *with a timezone*. A naive time gets a 422, never a guess. The
  default is now (from the injected clock).
- **Units** are in field names (`_km`, `_deg`, `_km_s`). Angles are degrees at the edge;
  internally the engine uses radians and km.
- **Every computed result** carries `computed: {calculated: true, method, earth_orientation}`,
  the element epoch, and freshness at the evaluation time. Positions are never presented as
  telemetry.
- **SGP4 failures** (e.g. `DECAYED`) return 200 with `sgp4_status` and null positions: it's
  a valid physical answer, not a server error. Ground tracks stop at the first failure and
  report it. All endpoints use **checked** propagation, so a failure is permanent and a
  decayed object never reappears with a spurious position (see sgp4-verification.md).
- Unknown satellites return 404; invalid parameters return 422 with the reason.

## 6. Verification

- **78 backend tests** run the real ingestion pipeline on the committed CelesTrak fixture
  (no network): the provider against a mocked transport (HTTP errors, timeouts, plain-text
  answers, size cap, rejection of injected group names), the rate limit and error backoff,
  per-record rejection with reasons, duplicates and history, provenance, and every endpoint.
- **API values equal the engine exactly.** State, ITRF, geodetic and look angles are compared
  for equality with direct engine calls (JSON floats round-trip losslessly). The orbit
  summary equals `Sgp4Propagator.mean_orbit`.
- **Decay.** GXIBA-1 (a high-drag CubeSat in the fixture) is predicted to decay about 40 days
  after epoch. The state, positions and ground-track endpoints report `DECAYED` correctly.
- **Live smoke test (2026-11-29).** `astrovision ingest visual`: 156/156 records accepted.
  An immediate rerun from a separate process was refused by the persisted rate limit. The
  server on that data returned the ISS at 421.5 km and −13.4° latitude, labelled current.

## 7. Performance (live catalogue, 2026-11-29)

CelesTrak `active` group: **16 929 records, all accepted** (17 056 objects including
`visual`). Measured with `curl` against the local server:

| Operation | Before | After | How |
|---|---|---|---|
| `GET /positions` (17 055 objects) | 7.5 s | **0.12–0.22 s** (3.4 s for the first call after start-up) | engine `PropagatorBatch`: one C++ call, frame transform computed once per instant, NumPy out (the engine part takes 29 ms); cached catalogue snapshot validated by a version query; serialised once, with no FastAPI re-validation |
| `GET /catalog/status` | 2.6 s | snapshot-based | same snapshot plus vectorised freshness |
| `GET /sky` (17 055 objects) | — | 0.25 s | `PropagatorBatch::sky_at`: the Sun once per instant, look angles and shadow test per satellite in one C++ call |
| `GET /satellites/{id}/passes` (10 days) | — | 0.25 s ISS, 0.37 s GEO | engine pass search (grid of P/100, refined maxima, bisected roots) |
| Ingest 16 915 records | 102 s | **16 s** | bulk prefetch of satellites and content hashes, a single flush |

The engine's batch results are bit-identical to the per-satellite path
(`test_positions_equal_the_state_endpoint_exactly`).

## 8. Known limitations

- **No IERS Earth orientation yet** (UT1 = UTC, no polar motion): up to about 420 m
  east-west. Every response says so.
- **Ingestion** still builds ORM objects per record (~1 ms each). That's fine every 2 h; a
  Core bulk insert would be faster if it's ever needed.
- **One scheduler per database.** Two schedulers could both see a group as due and fetch it
  twice. The deployment runs one dedicated `astrovision schedule` process; don't enable
  `ASTROVISION_SCHEDULER_ENABLED` in multi-worker API processes.
