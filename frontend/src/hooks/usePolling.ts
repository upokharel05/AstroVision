import { useEffect, useRef, useState } from 'react'

import { ApiError } from '../api/health'

export type PollState<T> =
  | { kind: 'loading' }
  | { kind: 'ok'; data: T; receivedAt: number }
  | { kind: 'error'; message: string; lastData: T | null }

/**
 * Calls `load` now and then every `intervalMs` while the page is visible.
 *
 * - The previous request is aborted when a new one starts or on unmount, so a slow response
 *   can never overwrite a newer one.
 * - Polling pauses while the tab is hidden and resumes immediately when it is shown.
 * - On error the last good data is kept alongside the message, so the UI can show both.
 * - `key` restarts polling (e.g. a different selected satellite); `null` disables it.
 */
export function usePolling<T>(
  load: (signal: AbortSignal) => Promise<T>,
  intervalMs: number,
  key: unknown,
): PollState<T> {
  const [state, setState] = useState<PollState<T>>({ kind: 'loading' })
  // Always call the latest `load` without restarting the poll when its identity changes.
  const loadRef = useRef(load)
  useEffect(() => {
    loadRef.current = load
  })
  const lastData = useRef<T | null>(null)

  useEffect(() => {
    if (key === null) return
    let controller: AbortController | null = null
    let timer: ReturnType<typeof setTimeout> | null = null
    let stopped = false
    lastData.current = null

    const tick = () => {
      if (stopped) return
      if (typeof document !== 'undefined' && document.hidden) return // resumed on visibility
      controller?.abort()
      const current = new AbortController()
      controller = current
      loadRef
        .current(current.signal)
        .then((data) => {
          if (current.signal.aborted || stopped) return
          lastData.current = data
          setState({ kind: 'ok', data, receivedAt: Date.now() })
        })
        .catch((err: unknown) => {
          if (current.signal.aborted || stopped) return
          if (err instanceof DOMException && err.name === 'AbortError') return
          const message = err instanceof ApiError ? err.message : 'Unexpected error'
          setState({ kind: 'error', message, lastData: lastData.current })
        })
        .finally(() => {
          if (!stopped) timer = setTimeout(tick, intervalMs)
        })
    }

    const onVisibility = () => {
      if (!document.hidden) {
        if (timer) clearTimeout(timer)
        tick()
      }
    }

    tick()
    document.addEventListener('visibilitychange', onVisibility)
    return () => {
      stopped = true
      controller?.abort()
      if (timer) clearTimeout(timer)
      document.removeEventListener('visibilitychange', onVisibility)
    }
  }, [key, intervalMs])

  return key === null ? { kind: 'loading' } : state
}

/** The freshest data available in a poll state (the last good value on error). */
export function latest<T>(state: PollState<T>): T | null {
  if (state.kind === 'ok') return state.data
  if (state.kind === 'error') return state.lastData
  return null
}
