import { describe, expect, it } from 'vitest'

import { positionsSchema } from '../api/schemas'
import { FRESHNESS_COLOR } from '../format'
import { fixtures } from '../test/fixtures'
import { trackWindow } from '../trackWindow'
import { pointsFromPositions, sameMembership } from './model'

describe('pointsFromPositions', () => {
  const positions = positionsSchema.parse(fixtures.positions)
  const pts = pointsFromPositions(positions)

  it('converts the API ITRF kilometres to metres without any other change', () => {
    expect(pts.ids).toEqual(positions.norad_id)
    for (let i = 0; i < positions.count; i++) {
      expect(pts.xyzMeters[3 * i]).toBe((positions.x_itrf_km[i] ?? 0) * 1000)
      expect(pts.xyzMeters[3 * i + 1]).toBe((positions.y_itrf_km[i] ?? 0) * 1000)
      expect(pts.xyzMeters[3 * i + 2]).toBe((positions.z_itrf_km[i] ?? 0) * 1000)
    }
  })

  it('places every point at a plausible orbital radius (LEO stations: 6700-6900 km)', () => {
    for (let i = 0; i < positions.count; i++) {
      const r = Math.hypot(pts.xyzMeters[3 * i] ?? 0, pts.xyzMeters[3 * i + 1] ?? 0, pts.xyzMeters[3 * i + 2] ?? 0)
      expect(r / 1000).toBeGreaterThan(6600)
      expect(r / 1000).toBeLessThan(6900)
    }
  })

  it('colours points by freshness', () => {
    expect(pts.colors).toEqual(positions.freshness.map((f) => FRESHNESS_COLOR[f]))
  })
})

describe('sameMembership', () => {
  it('compares ids in order', () => {
    expect(sameMembership([1, 2, 3], [1, 2, 3])).toBe(true)
    expect(sameMembership([1, 2, 3], [1, 3, 2])).toBe(false)
    expect(sameMembership([1, 2], [1, 2, 3])).toBe(false)
    expect(sameMembership([], [])).toBe(true)
  })
})

describe('trackWindow', () => {
  it('spans half an orbit back and one ahead with ~450 points', () => {
    const now = Date.UTC(2026, 10, 28, 12)
    const w = trackWindow(now, 92.935)
    expect(new Date(w.startIso).getTime()).toBe(now - (92.935 * 60_000) / 2)
    expect(new Date(w.endIso).getTime()).toBe(now + 92.935 * 60_000)
    expect(w.stepS).toBe(30) // 1.5·92.9 min / 450 ≈ 18.6 s, floored at 30 s
    const geo = trackWindow(now, 1436)
    expect(geo.stepS).toBe(Math.round((1.5 * 1436 * 60) / 450)) // 287 s
  })
})
