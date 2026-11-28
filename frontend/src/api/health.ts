/**
 * Client for GET /api/v1/health.
 *
 * Responses are validated at runtime: the UI must never render fields it merely *assumes*
 * the backend sent. A 503 with a well-formed body is a valid "degraded" answer, not a
 * transport error.
 */

export interface EngineStatus {
  version: string
  self_check: 'pass' | 'fail'
  detail: string | null
}

export interface HealthResponse {
  status: 'ok' | 'degraded'
  service: string
  version: string
  engine: EngineStatus
  server_time_utc: string
}

export interface HealthResult {
  health: HealthResponse
  httpStatus: number
  requestId: string | null
}

export class ApiError extends Error {
  readonly httpStatus: number | null

  constructor(message: string, httpStatus: number | null = null) {
    super(message)
    this.name = 'ApiError'
    this.httpStatus = httpStatus
  }
}

function isRecord(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null
}

function isEngineStatus(value: unknown): value is EngineStatus {
  return (
    isRecord(value) &&
    typeof value.version === 'string' &&
    (value.self_check === 'pass' || value.self_check === 'fail') &&
    (value.detail === null || typeof value.detail === 'string')
  )
}

export function isHealthResponse(value: unknown): value is HealthResponse {
  return (
    isRecord(value) &&
    (value.status === 'ok' || value.status === 'degraded') &&
    typeof value.service === 'string' &&
    typeof value.version === 'string' &&
    isEngineStatus(value.engine) &&
    typeof value.server_time_utc === 'string' &&
    !Number.isNaN(Date.parse(value.server_time_utc))
  )
}

export async function fetchHealth(signal?: AbortSignal): Promise<HealthResult> {
  let response: Response
  try {
    response = await fetch('/api/v1/health', signal ? { signal } : {})
  } catch (err) {
    if (err instanceof DOMException && err.name === 'AbortError') throw err
    throw new ApiError('Backend unreachable')
  }

  if (response.status !== 200 && response.status !== 503) {
    throw new ApiError(`Unexpected HTTP ${response.status}`, response.status)
  }

  let body: unknown
  try {
    body = await response.json()
  } catch {
    throw new ApiError('Health response is not valid JSON', response.status)
  }
  if (!isHealthResponse(body)) {
    throw new ApiError('Health response has an unexpected shape', response.status)
  }
  return {
    health: body,
    httpStatus: response.status,
    requestId: response.headers.get('X-Request-ID'),
  }
}
