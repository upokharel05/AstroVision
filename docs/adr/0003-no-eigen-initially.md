# ADR 0003 — Defer Eigen; use a small in-house Vec3/Mat3

**Status:** Accepted (revisit for orbit determination / covariance work)

## Context
The engine's linear algebra is limited to 3-vectors, 3×3 rotation matrices, dot and cross
products, and norms.

## Decision
Provide a small, `constexpr`, fully unit-tested `Vec3`/`Mat3` in `astrovision/vec3.hpp`
instead of depending on Eigen.

## Consequences
- One fewer dependency, simpler pybind11 type conversions, and clearer compiler errors.
- If we add least-squares orbit determination, covariance propagation or other dense
  linear algebra, Eigen becomes the right tool and this decision is revisited.
