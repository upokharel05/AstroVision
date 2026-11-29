import { describe, expect, it, vi } from 'vitest'

import { fixtures, jsonResponse } from '../test/fixtures'
import { api, getJson } from './client'
import { ApiError } from './health'
import { stateSchema } from './schemas'

describe('getJson', () => {
  it('returns validated data and builds the query string', async () => {
    const fetchMock = vi.fn().mockResolvedValue(jsonResponse(fixtures.satellitesSearchIss))
    vi.stubGlobal('fetch', fetchMock)
    const list = await api.searchSatellites('ISS', 'norad_id', 25)
    expect(list.items[0]?.name).toBe('ISS (ZARYA)')
    expect(fetchMock.mock.calls[0]?.[0]).toBe('/api/v1/satellites?q=ISS&sort=norad_id&limit=25')
  })

  it('omits empty query parameters', async () => {
    const fetchMock = vi.fn().mockResolvedValue(jsonResponse(fixtures.satellitesRecent))
    vi.stubGlobal('fetch', fetchMock)
    await api.searchSatellites('', 'recently_fetched', 5)
    expect(fetchMock.mock.calls[0]?.[0]).toBe('/api/v1/satellites?sort=recently_fetched&limit=5')
  })

  it('rejects a response that does not match the schema', async () => {
    vi.stubGlobal('fetch', vi.fn().mockResolvedValue(jsonResponse({ ...fixtures.state, teme: 'x' })))
    await expect(getJson('/x', stateSchema)).rejects.toThrow(/Unexpected response from \/x/)
  })

  it('reports HTTP errors with the API detail', async () => {
    vi.stubGlobal('fetch', vi.fn().mockResolvedValue(jsonResponse({ detail: 'no element set for NORAD ID 1' }, 404)))
    await expect(api.satellite(1)).rejects.toEqual(
      new ApiError('HTTP 404: "no element set for NORAD ID 1"', 404),
    )
  })

  it('reports network failure', async () => {
    vi.stubGlobal('fetch', vi.fn().mockRejectedValue(new TypeError('Failed to fetch')))
    await expect(api.positions()).rejects.toThrow('Backend unreachable')
  })
})
