/**
 * Real API responses recorded by scripts/export_api_fixtures.py (an API contract snapshot,
 * kept current by backend/tests/test_api_contract.py).
 */
import catalogStatus from './fixtures/catalog-status.json'
import groundTrack from './fixtures/ground-track-25544.json'
import passes from './fixtures/passes-25544-boulder.json'
import positions from './fixtures/positions.json'
import satellite from './fixtures/satellite-25544.json'
import satellitesRecent from './fixtures/satellites-recent.json'
import satellitesSearchIss from './fixtures/satellites-search-iss.json'
import sky from './fixtures/sky-boulder.json'
import stateDecayed from './fixtures/state-67685-decayed.json'
import state from './fixtures/state-25544.json'

export const fixtures = {
  catalogStatus,
  groundTrack,
  passes,
  positions,
  satellite,
  satellitesRecent,
  satellitesSearchIss,
  sky,
  state,
  stateDecayed,
} as const

export function jsonResponse(body: unknown, status = 200): Response {
  return new Response(JSON.stringify(body), {
    status,
    headers: { 'Content-Type': 'application/json' },
  })
}

/**
 * A fetch stub that answers by exact URL path, like the real backend would. A route may be a
 * body or a function of the request URL. Unknown paths fail the test loudly.
 */
export function routeFetch(routes: Record<string, unknown>) {
  return async (input: RequestInfo | URL): Promise<Response> => {
    const url = new URL(typeof input === 'string' ? input : input.toString(), 'http://localhost')
    if (!(url.pathname in routes)) throw new Error(`unexpected request ${url.pathname}${url.search}`)
    const route = routes[url.pathname]
    return jsonResponse(typeof route === 'function' ? (route as (u: URL) => unknown)(url) : route)
  }
}
