# CelesTrak GP fixture: `stations` group, 2026-11-28

Public General Perturbations (GP) element sets, as distributed by CelesTrak and originally
produced by the US Space Force's 18th Space Defense Squadron. Retrieved once, by two
requests, for use as a test fixture, in line with CelesTrak's usage policy
(https://celestrak.org/NORAD/documentation/gp-data-formats.php).

| File | Source URL | SHA-256 |
|---|---|---|
| `stations-2026-11-28.json` | `https://celestrak.org/NORAD/elements/gp.php?GROUP=stations&FORMAT=json` | `f7646ae63f2aae8ee42d44fbd5c7369fd5df23bf404355a284c695dea06bd5df` |
| `stations-2026-11-28.tle` | `https://celestrak.org/NORAD/elements/gp.php?GROUP=stations&FORMAT=tle` | `c76a8e2ee7c3e4adc8824436b372f5256e6f9ce13544b13a73f4339951781399` |

Retrieved 2026-11-28 ~23:37 UTC. The files are unmodified and stored with `-text` (see
`.gitattributes`).

**Why both formats.** They encode the same element sets, so they let us check that the TLE and
OMM parsers agree (`engine/tests/python/test_omm_fixture.py`). The JSON has **18** objects but
the TLE file only **13**: the five objects with catalogue numbers above 99 999 (100057, 100712,
100882, 101457, 101512) cannot be written in the TLE format and are left out of it. This is
the concrete reason AstroVision ingests OMM first (docs/adr/0005).

These element sets go stale within days. They are test inputs for format and propagation
consistency, not current orbits.
