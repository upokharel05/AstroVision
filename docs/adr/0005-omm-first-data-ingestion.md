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
