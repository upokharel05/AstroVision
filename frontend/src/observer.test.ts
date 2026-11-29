import { describe, expect, it } from 'vitest'

import { compass, loadSite, parseSite, saveSite } from './observer'

function memoryStorage() {
  const m = new Map<string, string>()
  return {
    getItem: (k: string) => m.get(k) ?? null,
    setItem: (k: string, v: string) => void m.set(k, v),
    removeItem: (k: string) => void m.delete(k),
  }
}

describe('parseSite', () => {
  it('accepts a valid site and defaults the height to 0', () => {
    expect(parseSite({ latitude: '40.015', longitude: '-105.27', height: '' })).toEqual({
      ok: true,
      site: { latitudeDeg: 40.015, longitudeDeg: -105.27, heightM: 0 },
    })
  })

  it('rejects empty and out-of-range values with a message per field', () => {
    const r = parseSite({ latitude: '', longitude: '181', height: '20000' })
    expect(r.ok).toBe(false)
    if (!r.ok) expect(Object.keys(r.errors).sort()).toEqual(['height', 'latitude', 'longitude'])
    expect(parseSite({ latitude: 'north', longitude: '0', height: '0' }).ok).toBe(false)
  })
})

describe('site storage', () => {
  it('round-trips, clears, and ignores corrupt entries', () => {
    const storage = memoryStorage()
    expect(loadSite(storage)).toBeNull()
    saveSite({ latitudeDeg: -33.9, longitudeDeg: 18.4, heightM: 10 }, storage)
    expect(loadSite(storage)).toEqual({ latitudeDeg: -33.9, longitudeDeg: 18.4, heightM: 10 })
    saveSite(null, storage)
    expect(loadSite(storage)).toBeNull()
    storage.setItem('astrovision.observer.v1', '{"latitudeDeg": 95, "longitudeDeg": 0, "heightM": 0}')
    expect(loadSite(storage)).toBeNull()
    storage.setItem('astrovision.observer.v1', 'not json')
    expect(loadSite(storage)).toBeNull()
  })
})

describe('compass', () => {
  it.each([
    [0, 'N'],
    [359, 'N'],
    [11.2, 'N'],
    [11.3, 'NNE'],
    [90, 'E'],
    [202.5, 'SSW'],
    [-90, 'W'],
  ])('%f° is %s', (az, name) => {
    expect(compass(az)).toBe(name)
  })
})
