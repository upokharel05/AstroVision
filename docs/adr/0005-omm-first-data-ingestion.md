# ADR 0005 — OMM JSON from CelesTrak as the primary element source

**Status:** Accepted

## Context
The fixed-column TLE format cannot represent catalogue numbers above 99999. CelesTrak
publishes the same GP data as CCSDS Orbit Mean-Elements Messages (OMM) in JSON, XML, KVN
and CSV.

## Decision
- Ingest CelesTrak GP data as **OMM JSON**. TLE parsing is still implemented, for
  interoperability and for the SGP4 verification set.
- Fetch through an `ElementProvider` protocol so other providers can be added.
- Record provenance (provider, fetch time, epoch, content hash) with every element set.
- Rate-limit fetches to at most one per group per ~2 h, matching CelesTrak's update cadence
  and usage policy.

## Consequences
The internal `MeanElements` type is format-neutral, and both the TLE and OMM parsers produce
it.

## Evidence (2026-11-28, CelesTrak `stations` group in both formats)
- **Coverage.** The OMM JSON has 18 objects; the TLE file has 13. The five missing are exactly
  those with catalogue numbers above 99 999, including crewed and cargo vehicles.
- **Precision.** For 7 of the 13 shared objects the TLE truncates eccentricity and rounds B\*
  and n̈/6, which changes predicted positions by 0.3 to 7.1 m over ±3 days.
- Details and tests: `docs/math/omm.md`, `engine/tests/python/test_omm_fixture.py`.
