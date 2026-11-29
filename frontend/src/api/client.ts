/**
 * Typed, validated access to the AstroVision REST API.
 */
import type { z } from 'zod'

import { ApiError } from './health'
import type { ObserverSite } from '../observer'
import {
  catalogStatusSchema,
  groundTrackSchema,
  passesSchema,
  positionsSchema,
  satelliteDetailSchema,
  satelliteListSchema,
  skySchema,
  stateSchema,
  type CatalogStatus,
  type GroundTrack,
  type Passes,
  type Positions,
  type SatelliteDetail,
  type SatelliteList,
  type SatelliteState,
  type Sky,
} from './schemas'

const BASE = '/api/v1'

type Query = Record<string, string | number | undefined>

function url(path: string, query: Query = {}): string {
  const params = new URLSearchParams()
  for (const [key, value] of Object.entries(query)) {
    if (value !== undefined) params.set(key, String(value))
  }
  const qs = params.toString()
  return `${BASE}${path}${qs ? `?${qs}` : ''}`
}

/** GET + JSON + schema validation. Aborts propagate as AbortError; everything else is ApiError. */
export async function getJson<T>(
  path: string,
  schema: z.ZodType<T>,
  query: Query = {},
  signal?: AbortSignal,
): Promise<T> {
  let response: Response
  try {
    response = await fetch(url(path, query), signal ? { signal } : {})
  } catch (err) {
    if (err instanceof DOMException && err.name === 'AbortError') throw err
    throw new ApiError('Backend unreachable')
  }
  if (!response.ok) {
    let detail = ''
    try {
      const body: unknown = await response.json()
      if (typeof body === 'object' && body !== null && 'detail' in body) {
        detail = `: ${JSON.stringify((body as { detail: unknown }).detail)}`
      }
    } catch {
      // body was not JSON; the status code is enough
    }
    throw new ApiError(`HTTP ${response.status}${detail}`, response.status)
  }
  let body: unknown
  try {
    body = await response.json()
  } catch {
    throw new ApiError('Response is not valid JSON', response.status)
  }
  const parsed = schema.safeParse(body)
  if (!parsed.success) {
    throw new ApiError(`Unexpected response from ${path}: ${parsed.error.issues[0]?.message ?? 'invalid'}`)
  }
  return parsed.data
}

export type CatalogSort = 'norad_id' | 'recently_fetched' | 'epoch_desc'

export const api = {
  catalogStatus: (signal?: AbortSignal): Promise<CatalogStatus> =>
    getJson('/catalog/status', catalogStatusSchema, {}, signal),

  searchSatellites: (
    q: string,
    sort: CatalogSort,
    limit: number,
    signal?: AbortSignal,
  ): Promise<SatelliteList> =>
    getJson('/satellites', satelliteListSchema, { q: q || undefined, sort, limit }, signal),

  satellite: (noradId: number, signal?: AbortSignal): Promise<SatelliteDetail> =>
    getJson(`/satellites/${noradId}`, satelliteDetailSchema, {}, signal),

  state: (noradId: number, signal?: AbortSignal): Promise<SatelliteState> =>
    getJson(`/satellites/${noradId}/state`, stateSchema, {}, signal),

  groundTrack: (
    noradId: number,
    startIso: string,
    endIso: string,
    stepS: number,
    signal?: AbortSignal,
  ): Promise<GroundTrack> =>
    getJson(
      `/satellites/${noradId}/ground-track`,
      groundTrackSchema,
      { start: startIso, end: endIso, step_s: stepS },
      signal,
    ),

  positions: (signal?: AbortSignal): Promise<Positions> =>
    getJson('/positions', positionsSchema, {}, signal),

  passes: (
    noradId: number,
    site: ObserverSite,
    days: number,
    minElevationDeg: number,
    signal?: AbortSignal,
  ): Promise<Passes> =>
    getJson(
      `/satellites/${noradId}/passes`,
      passesSchema,
      { ...siteQuery(site), days, min_elevation_deg: minElevationDeg },
      signal,
    ),

  sky: (site: ObserverSite, signal?: AbortSignal): Promise<Sky> =>
    getJson('/sky', skySchema, siteQuery(site), signal),
}

function siteQuery(site: ObserverSite): Query {
  return { lat: site.latitudeDeg, lon: site.longitudeDeg, height_m: site.heightM }
}
