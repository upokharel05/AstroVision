# OMM (CCSDS Orbit Mean-Elements Message) interpretation

Implementation: `engine/include/astrovision/omm.hpp`, `engine/src/omm.cpp`.
Standard: CCSDS 502.0-B, *Orbit Data Messages* (the OMM part), as used by CelesTrak and
Space-Track for SGP4 GP data.

## 1. Responsibilities

OMM comes as JSON, XML, KVN and CSV, and every encoding uses the same CCSDS keywords. So the
work is split:

| Layer | Does |
|---|---|
| Python ingestion (Phase 3) | Decodes the *container* only. For JSON that is `json.loads(text, parse_float=str, parse_int=str)`, so each value reaches the engine as its **original decimal text**, with no intermediate float |
| C++ `parse_omm(fields)` | Required keywords, number and epoch parsing, header checks, units, domain validation. One code path for every format |

Both TLE and OMM produce the same format-neutral `MeanElements`, in the same units:
rev/day, degrees, 1/ER, ṅ/2 [rev/day²], n̈/6 [rev/day³].

## 2. Rules

- **Required keywords:** `NORAD_CAT_ID` (1 to 999 999 999), `EPOCH`, `MEAN_MOTION`,
  `ECCENTRICITY`, `INCLINATION`, `RA_OF_ASC_NODE`, `ARG_OF_PERICENTER`, `MEAN_ANOMALY`, `BSTAR`.
- **Optional keywords:** `MEAN_MOTION_DOT`, `MEAN_MOTION_DDOT`, `EPHEMERIS_TYPE`,
  `CLASSIFICATION_TYPE`, `ELEMENT_SET_NO`, `REV_AT_EPOCH`, `OBJECT_ID`.
- **Header checks.** When present, `CENTER_NAME` must be EARTH, `REF_FRAME` TEME,
  `TIME_SYSTEM` UTC and `MEAN_ELEMENT_THEORY` SGP4 (or `SGP/SGP4`). Anything else means the
  numbers aren't SGP4 mean elements, and they are refused.
- **SGP4-XP is refused**, whether flagged by `MEAN_ELEMENT_THEORY` or by `EPHEMERIS_TYPE = 4`,
  and in TLEs too (column 63). XP elements are fitted to a different theory, and standard
  SGP4 would propagate them without any error, just to the wrong place.
- **Numbers** use strict decimal syntax with an optional exponent. `nan`, `inf`, hex, units
  and trailing text are rejected by syntax, before conversion.
- **Epoch.** Both CCSDS forms are accepted: calendar `YYYY-MM-DDThh:mm:ss[.f…][Z]` and
  ordinal `YYYY-DDDThh:mm:ss[.f…][Z]`. The day fraction is built from the integer seconds of
  day plus a correctly rounded fraction, so a nanosecond is resolved to one ulp (~0.5% of a
  ns). **Leap seconds (`:60`) are rejected**: `UtcTime` cannot represent them, and treating
  one as the next second would put a LEO object ~7.7 km off.
- **International designator** is normalised to COSPAR `YYYY-NNNP[PP]` from either the TLE
  form (`98067XT` → `1998-067XT`) or the OMM form. A malformed designator is metadata, so it
  never makes an element set unusable.

## 3. Validation on real data: OMM vs TLE for the same element sets

Fixture: CelesTrak `stations` group, retrieved 2026-11-28 in both formats
(`engine/tests/data/celestrak/PROVENANCE.md`).

**Coverage.** The JSON holds 18 objects and the TLE file 13. The missing five are
*exactly* those with catalogue numbers above 99 999, which TLEs cannot represent: 100057
SOYUZ-MS 29, 100712 PROGRESS-MS 35, 100882 CREW DRAGON 13, 101457 PROGRESS-MS 36 and
101512 SHENZHOU-24. A TLE-only system would silently lose new crewed and cargo vehicles.

**Precision.** For 7 of the 13 shared objects, the TLE is a *lossy rendering* of the OMM.
From this data, CelesTrak's TLE writer:

| Field | TLE width | Rule (verified in exact decimal arithmetic) | Example |
|---|---|---|---|
| eccentricity | 7 decimals | **truncated** | `0.00114967` → `0.0011496` |
| B\* | 5 significant digits | **rounded** | `0.00063834643` → ` 63835-3` |
| n̈/6 | 5 significant digits | **rounded** | `5.6867601e-5` → ` 56868-4` |

All other fields agree bit for bit, and the epochs agree to ≤ 2 ulp (both formats print a
multiple of 0.864 ms exactly). The resulting orbit difference over ±3 days:

| Objects | TLE vs OMM | after replacing the 3 quantised fields with the TLE's |
|---|---|---|
| 6 older station modules (values fit TLE precision) | 0 m | 0 km |
| 7 newer objects | **0.3 – 7.1 m** | **0 km** (bit-identical) |

So the whole difference comes from TLE precision. It is metres, far below SGP4's ~1 km
error, but OMM keeps information that TLE discards. That's a second reason, after catalogue
numbers, for ingesting OMM first (ADR 0005).

### Other tests (`engine/tests/test_omm.cpp`)
- The CelesTrak ISS record parsed from OMM equals the same element set parsed from TLE.
- Nine-digit catalogue numbers are accepted up to 999 999 999 and rejected beyond.
- Both epoch forms agree, `Z` suffixes and surrounding blanks are accepted, and 12 malformed
  epochs plus a leap second are rejected with clear messages.
- Missing, empty or malformed values are rejected (ten invalid number spellings); optional
  keywords may be absent.
- Other frames, centres, time systems and theories (GCRF, MOON, TAI, DSST, SGP4-XP) are
  refused.
- Out-of-domain elements are rejected (e ≥ 1, i < 0, n = 0).
