/**
 * Pure helpers between API data and the globe (no Cesium, so they can be unit-tested).
 *
 * Positions arrive in ITRF (Earth-fixed) kilometres. Cesium's globe is drawn in an
 * Earth-fixed frame in metres, so the only conversion is km → m. There's no frame rotation
 * and no propagation here: every point drawn is a point the API returned.
 */
import type { Freshness, Positions } from '../api/schemas'
import { FRESHNESS_COLOR } from '../format'

export interface GlobePoints {
  ids: number[]
  /** Interleaved x, y, z in metres (ITRF). */
  xyzMeters: Float64Array
  colors: string[]
  freshness: Freshness[]
}

export function pointsFromPositions(p: Positions): GlobePoints {
  const n = p.count
  const xyz = new Float64Array(3 * n)
  for (let i = 0; i < n; i++) {
    xyz[3 * i] = (p.x_itrf_km[i] ?? Number.NaN) * 1000
    xyz[3 * i + 1] = (p.y_itrf_km[i] ?? Number.NaN) * 1000
    xyz[3 * i + 2] = (p.z_itrf_km[i] ?? Number.NaN) * 1000
  }
  return {
    ids: p.norad_id.slice(),
    xyzMeters: xyz,
    colors: p.freshness.map((f) => FRESHNESS_COLOR[f]),
    freshness: p.freshness.slice(),
  }
}

/** True if both lists hold the same satellites in the same order (points can be moved in place). */
export function sameMembership(a: readonly number[], b: readonly number[]): boolean {
  if (a.length !== b.length) return false
  for (let i = 0; i < a.length; i++) {
    if (a[i] !== b[i]) return false
  }
  return true
}
