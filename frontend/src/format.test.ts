import { describe, expect, it } from 'vitest'

import { ageDays, fixed, latitude, longitude, utc } from './format'

describe('format', () => {
  it('formats signed coordinates with hemispheres', () => {
    expect(latitude(51.6)).toBe('51.600°N')
    expect(latitude(-13.41234)).toBe('13.412°S')
    expect(longitude(124.0669)).toBe('124.067°E')
    expect(longitude(-105.27)).toBe('105.270°W')
  })

  it('formats UTC timestamps', () => {
    expect(utc('2026-11-28T00:58:03.424224Z')).toBe('2026-11-28 00:58:03 UTC')
    expect(utc('not a date')).toBe('—')
  })

  it('formats signed element age', () => {
    expect(ageDays(0.9642)).toBe('+0.96 d')
    expect(ageDays(-2.1)).toBe('−2.10 d')
  })

  it('renders missing numbers as a dash', () => {
    expect(fixed(null, 2)).toBe('—')
    expect(fixed(Number.NaN, 2)).toBe('—')
    expect(fixed(1.23456, 2)).toBe('1.23')
  })
})
