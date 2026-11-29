import { useEffect, useState } from 'react'

import { api } from '../api/client'
import type { SatelliteSummary } from '../api/schemas'
import { latest, usePolling } from '../hooks/usePolling'
import { FreshnessBadge } from './FreshnessBadge'

const DEBOUNCE_MS = 250

/**
 * Search by name, NORAD ID or designator. With an empty query it lists the most recently
 * fetched element sets ("recently updated").
 */
export function SatelliteSearch({
  selectedId,
  onSelect,
}: {
  selectedId: number | null
  onSelect: (noradId: number) => void
}) {
  const [text, setText] = useState('')
  const [query, setQuery] = useState('')

  useEffect(() => {
    const t = setTimeout(() => setQuery(text.trim()), DEBOUNCE_MS)
    return () => clearTimeout(t)
  }, [text])

  const sort = query ? 'norad_id' : 'recently_fetched'
  const state = usePolling(
    (signal) => api.searchSatellites(query, sort, 25, signal),
    60_000,
    `search:${query}`,
  )
  const data = latest(state)

  return (
    <section className="panel" aria-labelledby="search-title">
      <header className="panel-header">
        <h2 id="search-title">Satellites</h2>
      </header>
      <input
        className="search"
        type="search"
        placeholder="Name, NORAD ID or designator"
        aria-label="Search satellites"
        value={text}
        maxLength={64}
        onChange={(e) => setText(e.target.value)}
      />
      <p className="muted small">
        {query ? `${data?.total ?? '…'} matches` : 'Recently updated element sets'}
      </p>
      {state.kind === 'error' && (
        <p role="alert" className="status-bad">
          {state.message}
        </p>
      )}
      <ul className="result-list" aria-label="Search results">
        {data?.items.map((s) => (
          <ResultRow key={s.norad_id} sat={s} selected={s.norad_id === selectedId} onSelect={onSelect} />
        ))}
      </ul>
    </section>
  )
}

function ResultRow({
  sat,
  selected,
  onSelect,
}: {
  sat: SatelliteSummary
  selected: boolean
  onSelect: (noradId: number) => void
}) {
  return (
    <li>
      <button
        type="button"
        className={`result ${selected ? 'selected' : ''}`}
        aria-pressed={selected}
        onClick={() => onSelect(sat.norad_id)}
      >
        <span className="result-name">{sat.name || '(unnamed)'}</span>
        <span className="muted mono small">
          {sat.norad_id} · {sat.international_designator || '—'}
        </span>
        <FreshnessBadge info={sat.freshness} />
      </button>
    </li>
  )
}
