import { describe, expect, it, vi } from 'vitest'

import { ApiError, fetchHealth, isHealthResponse } from './health'

const healthy = {
  status: 'ok',
  service: 'astrovision-api',
  version: '0.1.0',
  engine: { version: '0.1.0', self_check: 'pass', detail: null },
  server_time_utc: '2026-11-28T21:23:31.666626Z',
}

function jsonResponse(body: unknown, status = 200, headers: Record<string, string> = {}) {
  return new Response(JSON.stringify(body), {
    status,
    headers: { 'Content-Type': 'application/json', ...headers },
  })
}

describe('isHealthResponse', () => {
  it('accepts a well-formed response', () => {
    expect(isHealthResponse(healthy)).toBe(true)
  })

  it.each([
    ['missing engine', { ...healthy, engine: undefined }],
    ['unknown status', { ...healthy, status: 'fine' }],
    ['bad self_check', { ...healthy, engine: { ...healthy.engine, self_check: 'maybe' } }],
    ['unparseable time', { ...healthy, server_time_utc: 'yesterday' }],
    ['null', null],
  ])('rejects %s', (_label, value) => {
    expect(isHealthResponse(value)).toBe(false)
  })
})

describe('fetchHealth', () => {
  it('returns the parsed body and request id', async () => {
    vi.stubGlobal(
      'fetch',
      vi.fn().mockResolvedValue(jsonResponse(healthy, 200, { 'X-Request-ID': 'abc' })),
    )
    const result = await fetchHealth()
    expect(result.health.engine.self_check).toBe('pass')
    expect(result.requestId).toBe('abc')
    expect(result.httpStatus).toBe(200)
  })

  it('treats a well-formed 503 as a degraded answer, not an error', async () => {
    const degraded = { ...healthy, status: 'degraded', engine: { ...healthy.engine, self_check: 'fail', detail: 'x' } }
    vi.stubGlobal('fetch', vi.fn().mockResolvedValue(jsonResponse(degraded, 503)))
    const result = await fetchHealth()
    expect(result.health.status).toBe('degraded')
    expect(result.httpStatus).toBe(503)
  })

  it('raises ApiError on network failure', async () => {
    vi.stubGlobal('fetch', vi.fn().mockRejectedValue(new TypeError('Failed to fetch')))
    await expect(fetchHealth()).rejects.toEqual(new ApiError('Backend unreachable'))
  })

  it('raises ApiError on unexpected status', async () => {
    vi.stubGlobal('fetch', vi.fn().mockResolvedValue(jsonResponse({}, 500)))
    await expect(fetchHealth()).rejects.toThrow('Unexpected HTTP 500')
  })

  it('raises ApiError when the body has the wrong shape', async () => {
    vi.stubGlobal('fetch', vi.fn().mockResolvedValue(jsonResponse({ status: 'ok' })))
    await expect(fetchHealth()).rejects.toThrow('unexpected shape')
  })
})
