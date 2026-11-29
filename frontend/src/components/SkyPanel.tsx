import { api } from '../api/client'
import { fixed } from '../format'
import { latest, usePolling } from '../hooks/usePolling'
import { compass, siteKey, type ObserverSite } from '../observer'

const SKY_INTERVAL_MS = 10_000
const SHOWN = 12

/** What is above the observer's horizon right now, highest first (from /sky). */
export function SkyPanel({
  site,
  selectedId,
  onSelect,
}: {
  site: ObserverSite | null
  selectedId: number | null
  onSelect: (noradId: number) => void
}) {
  const sky = usePolling(
    (signal) => api.sky(site ?? { latitudeDeg: 0, longitudeDeg: 0, heightM: 0 }, signal),
    SKY_INTERVAL_MS,
    site ? siteKey(site) : null,
  )
  if (!site) return null
  const s = latest(sky)
  const visible = s ? s.visible.filter(Boolean).length : 0
  return (
    <section className="panel" aria-labelledby="sky-title">
      <header className="panel-header">
        <h2 id="sky-title">Overhead now</h2>
      </header>
      {sky.kind === 'loading' && <p role="status">Loading…</p>}
      {sky.kind === 'error' && (
        <p role="alert" className="status-bad">
          {sky.message}
        </p>
      )}
      {s && (
        <>
          <p data-testid="sky-summary">
            <strong>{s.count.toLocaleString('en-US')}</strong> above the horizon ·{' '}
            <strong>{visible.toLocaleString('en-US')}</strong> sunlit and visible
          </p>
          <p className="muted small">
            Sun {fixed(s.sun.elevation_deg, 1)}° ({s.observer_in_darkness ? 'dark enough to observe' : 'too bright: nothing is optically visible'})
            {s.not_placed > 0 && ` · ${s.not_placed} not placed by SGP4`}
          </p>
          <table className="data-table" aria-label="Satellites overhead">
            <thead>
              <tr>
                <th scope="col">Name</th>
                <th scope="col">Elev</th>
                <th scope="col">Az</th>
                <th scope="col">Range km</th>
                <th scope="col">
                  <abbr title="Sunlit and the observer in darkness">Vis</abbr>
                </th>
              </tr>
            </thead>
            <tbody>
              {s.norad_id.slice(0, SHOWN).map((id, i) => (
                <tr key={id} className={id === selectedId ? 'selected' : undefined}>
                  <td>
                    <button type="button" className="link-button" onClick={() => onSelect(id)}>
                      {s.name[i] || String(id)}
                    </button>
                  </td>
                  <td className="mono">{fixed(s.elevation_deg[i], 1)}°</td>
                  <td className="mono">
                    {fixed(s.azimuth_deg[i], 0)}° {compass(s.azimuth_deg[i] ?? 0)}
                  </td>
                  <td className="mono">{fixed(s.range_km[i], 0)}</td>
                  <td>{s.visible[i] ? '●' : s.sunlit[i] ? '○' : ''}</td>
                </tr>
              ))}
            </tbody>
          </table>
          {s.count > SHOWN && (
            <p className="muted small">Highest {SHOWN} of {s.count.toLocaleString('en-US')} shown.</p>
          )}
          <p className="muted small">● visible · ○ sunlit but the sky is too bright. Geometric elevations, no refraction.</p>
        </>
      )}
    </section>
  )
}
