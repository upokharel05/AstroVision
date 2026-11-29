import { describe, expect, it } from 'vitest'

import { fixtures } from '../test/fixtures'
import {
  catalogStatusSchema,
  groundTrackSchema,
  passesSchema,
  positionsSchema,
  satelliteDetailSchema,
  satelliteListSchema,
  skySchema,
  stateSchema,
} from './schemas'

// Contract: every recorded backend response must be accepted by the frontend's schemas.
describe('schemas accept real API responses', () => {
  it.each([
    ['catalog status', catalogStatusSchema, fixtures.catalogStatus],
    ['satellite list (recent)', satelliteListSchema, fixtures.satellitesRecent],
    ['satellite list (search)', satelliteListSchema, fixtures.satellitesSearchIss],
    ['satellite detail', satelliteDetailSchema, fixtures.satellite],
    ['state', stateSchema, fixtures.state],
    ['decayed state', stateSchema, fixtures.stateDecayed],
    ['ground track', groundTrackSchema, fixtures.groundTrack],
    ['positions', positionsSchema, fixtures.positions],
    ['passes', passesSchema, fixtures.passes],
    ['sky', skySchema, fixtures.sky],
  ])('%s', (_name, schema, body) => {
    const result = schema.safeParse(body)
    expect(result.success, JSON.stringify(result.error?.issues)).toBe(true)
  })
})

describe('schemas reject what the UI must not render', () => {
  it('positions with inconsistent column lengths', () => {
    const broken = { ...fixtures.positions, latitude_deg: fixtures.positions.latitude_deg.slice(1) }
    expect(positionsSchema.safeParse(broken).success).toBe(false)
  })

  it('sky with inconsistent column lengths', () => {
    const broken = { ...fixtures.sky, visible: fixtures.sky.visible.slice(1) }
    expect(skySchema.safeParse(broken).success).toBe(false)
  })

  it('a pass without a culmination', () => {
    const [first] = fixtures.passes.passes
    const { culmination: _dropped, ...broken } = first ?? fixtures.passes.passes[0]!
    expect(passesSchema.safeParse({ ...fixtures.passes, passes: [broken] }).success).toBe(false)
  })

  it('a computed state not marked as calculated', () => {
    const broken = { ...fixtures.state, computed: { ...fixtures.state.computed, calculated: false } }
    expect(stateSchema.safeParse(broken).success).toBe(false)
  })

  it('an unknown SGP4 status or freshness class', () => {
    expect(stateSchema.safeParse({ ...fixtures.state, sgp4_status: 'FINE' }).success).toBe(false)
    const badFreshness = { ...fixtures.state, freshness: { ...fixtures.state.freshness, status: 'fresh' } }
    expect(stateSchema.safeParse(badFreshness).success).toBe(false)
  })

  it('a malformed timestamp', () => {
    expect(stateSchema.safeParse({ ...fixtures.state, time: 'yesterday' }).success).toBe(false)
  })
})

describe('fixture facts the UI relies on', () => {
  it('decayed state has no position', () => {
    const s = stateSchema.parse(fixtures.stateDecayed)
    expect(s.sgp4_status).toBe('DECAYED')
    expect(s.geodetic).toBeNull()
  })

  it('positions carry the whole fixture catalogue', () => {
    expect(positionsSchema.parse(fixtures.positions).count).toBe(18)
  })
})

describe('observer fixture facts', () => {
  it('passes are ordered, non-overlapping, and some are visible', () => {
    const p = passesSchema.parse(fixtures.passes)
    expect(p.passes.length).toBe(12)
    const times = p.passes.flatMap((x) => [x.rise.time, x.culmination.time, x.set.time].map(Date.parse))
    expect(times).toEqual([...times].sort((a, b) => a - b))
    expect(p.passes.filter((x) => x.visible).length).toBe(3)
  })

  it('the sky snapshot is taken in darkness with the ISS visible, highest first', () => {
    const s = skySchema.parse(fixtures.sky)
    expect(s.observer_in_darkness).toBe(true)
    expect(s.sun.elevation_deg).toBeLessThan(-6)
    expect(s.name[0]).toBe('ISS (ZARYA)')
    expect(s.visible[0]).toBe(true)
    expect(s.elevation_deg).toEqual([...s.elevation_deg].sort((a, b) => b - a))
  })
})
