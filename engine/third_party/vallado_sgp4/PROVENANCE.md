# Provenance: Vallado SGP4 (C++)

| | |
|---|---|
| **Reference** | Vallado, D. A., Crawford, P., Hujsak, R., Kelso, T. S., *Revisiting Spacetrack Report #3*, AIAA 2006-6753 (2006) |
| **Main page** | https://celestrak.org/publications/AIAA/2006-6753/ |
| **Archive** | https://celestrak.org/publications/AIAA/2006-6753/AIAA-2006-6753.zip |
| **Archive SHA-256** | `3642043b706c76be87cf012db3f22e04da6b80498d00f515e51879e0ffadc115` (1,248,284 bytes) |
| **Retrieved** | 2026-11-28 |
| **Code version** | `SGP4Version "SGP4 Version 2020-07-13"` (SGP4.h); SGP4.cpp file date 2021-09-21 |
| **Usage terms** | No license; any use permitted, citation requested. See [LICENSE.txt](LICENSE.txt) |

## Vendored files (byte-identical to the archive)

| File | Archive path | SHA-256 |
|---|---|---|
| `SGP4.cpp` | `sgp4/cpp/SGP4/SGP4/SGP4.cpp` | `2ee7ad0e8f201e8251894083fe21e33a7aace2f43c871bf04357eb44a891b06e` |
| `SGP4.h` | `sgp4/cpp/SGP4/SGP4/SGP4.h` | `2a5ec44e059a52b3173d78d9a28bda8142b4f6497c1eb16febc2cea4b5006b0c` |

**These files must not be edited.** Git stores them with `-text` so that line-ending conversion
cannot change their bytes. To verify:

```
sha256sum engine/third_party/vallado_sgp4/SGP4.cpp engine/third_party/vallado_sgp4/SGP4.h
```

To upgrade: download a new archive, replace the files, update this table, and re-run the
verification suite (`engine/tests/test_sgp4_verification.cpp`).

## Verification data (in `engine/tests/data/vallado/`)

| File | Source | SHA-256 |
|---|---|---|
| `SGP4-VER.TLE` | archive `sgp4/cpp/testsgp4/TestSGP4/SGP4-VER.TLE` (identical copies elsewhere in the archive and in python-sgp4) | `d246d1d9d768ace445a38a965713fa9ba52d80fd8a41a0502ff83d7acffe2881` |
| `e/*.e` (32 files) | archive `sgp4/cpp/testsgp4/TestSGP4/*.e`: TEME ephemerides written by the 2021 C++ test driver. **Primary oracle.** | see archive |
| `TestSGP4.cpp.reference` | archive `sgp4/cpp/testsgp4/TestSGP4/TestSGP4.cpp`: the driver that produced the `.e` files, kept as documentation of the time-stepping rules (not compiled) | `3830c834f1b3b51081221c43ac172bafefbe47f51fa137e63b6d8e1e6afa3120` |
| `tcppver.out` | python-sgp4 2.27 (Brandon Rhodes, MIT), `sgp4/tcppver.out`: Vallado's C++ verification output, distributed with that package. **Secondary oracle**, covering all 33 cases | `7a46d8cd6dfd6eb65b3c662cb1ebd97f5e5cc5a2a2f5cf7c7767b9f1d0497e7e` |

The `.e` files are named by satellite number. `SGP4-VER.TLE` contains satellite 20413 twice,
so `20413.e` holds only the *second* run (t = 1 844 000 to 1 845 100 min). The first 20413
case is checked against `tcppver.out` only.

## How AstroVision uses the code
- Only `SGP4Funcs::sgp4init` and `SGP4Funcs::sgp4` are called in production. AstroVision
  parses TLE and OMM itself and performs the same unit conversions as `twoline2rv`.
  The verification tests additionally call `twoline2rv` to prove the conversions match.
- The code is compiled as a separate static library with compiler warnings disabled, because
  it is not ours to modify. It is never compiled with `-ffast-math` or similar: the
  verification tolerances assume IEEE-754 semantics without FMA contraction.
- `SGP4.h` is included only by `engine/src/sgp4.cpp`; it never appears in a public header.
