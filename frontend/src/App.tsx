import { lazy, Suspense, useCallback, useState } from 'react'

import { api } from './api/client'
import { CatalogOverview } from './components/CatalogOverview'
import { SatellitePanel } from './components/SatellitePanel'
import { SatelliteSearch } from './components/SatelliteSearch'
import { SystemStatus } from './components/SystemStatus'
import { latest, usePolling } from './hooks/usePolling'
import { trackWindow } from './trackWindow'

// Cesium is large and needs WebGL; load it on demand (and keep it out of unit tests).
const GlobeView = lazy(() => import('./globe/GlobeView'))

const POSITIONS_INTERVAL_MS = 5_000
const TRACK_INTERVAL_MS = 60_000

export default function App() {
  const [selectedId, setSelectedId] = useState<number | null>(null)
  const select = useCallback((id: number) => setSelectedId(id), [])

  const positions = usePolling(api.positions, POSITIONS_INTERVAL_MS, 'positions')
  const detail = usePolling((s) => api.satellite(selectedId ?? 0, s), 5 * 60_000, selectedId)
  const periodMin = latest(detail)?.norad_id === selectedId ? latest(detail)?.mean_orbit.period_min : undefined
  const track = usePolling(
    (s) => {
      const w = trackWindow(Date.now(), periodMin ?? 90)
      return api.groundTrack(selectedId ?? 0, w.startIso, w.endIso, w.stepS, s)
    },
    TRACK_INTERVAL_MS,
    selectedId !== null && periodMin !== undefined ? `${selectedId}:${periodMin}` : null,
  )

  const pos = latest(positions)
  return (
    <div className="console">
      <header className="console-header">
        <h1>AstroVision</h1>
        <span className="subtitle">Orbital Analysis Console</span>
        <span className="header-status" role="status" aria-live="polite">
          {positions.kind === 'error' && <span className="status-bad">Positions: {positions.message} · </span>}
          {pos
            ? `${pos.count.toLocaleString('en-US')} positions at ${pos.time.slice(11, 19)} UTC` +
              (pos.failed.length ? ` · ${pos.failed.length} not placed by SGP4` : '')
            : 'Loading positions…'}
        </span>
      </header>
      <p className="data-notice" role="note">
        Positions are calculated with SGP4 from public GP orbital elements. They are not live
        spacecraft telemetry.
      </p>
      <div className="layout">
        <aside className="sidebar">
          <CatalogOverview />
          <SatelliteSearch selectedId={selectedId} onSelect={select} />
          <SystemStatus />
        </aside>
        <main className="globe-area">
          <Suspense fallback={<p className="muted">Loading globe…</p>}>
            <GlobeView
              positions={pos}
              selectedId={selectedId}
              track={latest(track)}
              onSelect={select}
            />
          </Suspense>
        </main>
        <aside className="sidebar right">
          <SatellitePanel noradId={selectedId} detail={detail} />
        </aside>
      </div>
    </div>
  )
}
