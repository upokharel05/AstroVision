import { useCallback, useEffect, useState } from 'react'

import { ApiError, fetchHealth, type HealthResult } from '../api/health'

type State =
  | { kind: 'loading' }
  | { kind: 'loaded'; result: HealthResult }
  | { kind: 'error'; message: string }

/** Backend and orbital-engine status, from GET /api/v1/health. */
export function SystemStatus() {
  const [state, setState] = useState<State>({ kind: 'loading' })

  // Fetches and stores the outcome. It does not reset to "loading" itself: the initial state
  // already is "loading", and a manual refresh resets it in the click handler. That avoids a
  // synchronous setState inside the effect.
  const load = useCallback((signal?: AbortSignal) => {
    fetchHealth(signal)
      .then((result) => setState({ kind: 'loaded', result }))
      .catch((err: unknown) => {
        if (err instanceof DOMException && err.name === 'AbortError') return
        const message = err instanceof ApiError ? err.message : 'Unknown error'
        setState({ kind: 'error', message })
      })
  }, [])

  useEffect(() => {
    const controller = new AbortController()
    load(controller.signal)
    return () => controller.abort()
  }, [load])

  const refresh = () => {
    setState({ kind: 'loading' })
    load()
  }

  return (
    <section className="panel" aria-labelledby="system-status-title">
      <header className="panel-header">
        <h2 id="system-status-title">System Status</h2>
        <button type="button" onClick={refresh} disabled={state.kind === 'loading'}>
          Refresh
        </button>
      </header>
      {state.kind === 'loading' && <p role="status">Checking backend…</p>}
      {state.kind === 'error' && (
        <p role="alert" className="status-bad">
          Backend: {state.message}
        </p>
      )}
      {state.kind === 'loaded' && <StatusTable result={state.result} />}
    </section>
  )
}

function StatusTable({ result }: { result: HealthResult }) {
  const { health, requestId } = result
  const ok = health.status === 'ok'
  return (
    <dl className="kv">
      <dt>Service</dt>
      <dd>
        <span className={ok ? 'status-ok' : 'status-bad'} data-testid="service-status">
          {health.status.toUpperCase()}
        </span>{' '}
        {health.service} v{health.version}
      </dd>
      <dt>Orbital engine</dt>
      <dd>
        C++ v{health.engine.version} · self-check{' '}
        <span className={health.engine.self_check === 'pass' ? 'status-ok' : 'status-bad'}>
          {health.engine.self_check.toUpperCase()}
        </span>
        {health.engine.detail && <span className="detail"> — {health.engine.detail}</span>}
      </dd>
      <dt>Server time (UTC)</dt>
      <dd className="mono">{health.server_time_utc}</dd>
      {requestId && (
        <>
          <dt>Request ID</dt>
          <dd className="mono">{requestId}</dd>
        </>
      )}
    </dl>
  )
}
