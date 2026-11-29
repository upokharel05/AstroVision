import { useState } from 'react'

import { api } from '../api/client'
import type { Pass, Passes } from '../api/schemas'
import { fixed, utc } from '../format'
import { latest, usePolling } from '../hooks/usePolling'
import { compass, siteKey, type ObserverSite } from '../observer'
import { FreshnessBadge } from './FreshnessBadge'

const PASSES_INTERVAL_MS = 5 * 60_000
const DAYS = 3
const MIN_ELEVATIONS = [0, 10, 30] as const

/** Upcoming passes of the selected satellite over the observer (from /passes). */
export function PassesPanel({ noradId, site }: { noradId: number | null; site: ObserverSite | null }) {
  const [minElevation, setMinElevation] = useState<number>(10)
  const [visibleOnly, setVisibleOnly] = useState(false)
  const passes = usePolling(
    (signal) =>
      api.passes(noradId ?? 0, site ?? { latitudeDeg: 0, longitudeDeg: 0, heightM: 0 }, DAYS, minElevation, signal),
    PASSES_INTERVAL_MS,
    noradId !== null && site ? `${noradId}:${siteKey(site)}:${minElevation}` : null,
  )
  if (noradId === null) return null
  if (!site) {
    return (
      <section className="panel" aria-labelledby="passes-title">
        <h2 id="passes-title">Passes</h2>
        <p className="muted">Set an observer site to predict passes.</p>
      </section>
    )
  }

  const p = latest(passes)
  const current = p?.norad_id === noradId ? p : null
  const shown = current ? current.passes.filter((x) => !visibleOnly || x.visible) : []
  return (
    <section className="panel" aria-labelledby="passes-title">
      <header className="panel-header">
        <h2 id="passes-title">Passes · next {DAYS} days</h2>
      </header>
      <div className="form-actions small">
        <label>
          Min elevation{' '}
          <select value={minElevation} onChange={(e) => setMinElevation(Number(e.target.value))}>
            {MIN_ELEVATIONS.map((m) => (
              <option key={m} value={m}>
                {m}°
              </option>
            ))}
          </select>
        </label>
        <label>
          <input type="checkbox" checked={visibleOnly} onChange={(e) => setVisibleOnly(e.target.checked)} /> Visible
          only
        </label>
      </div>
      {passes.kind === 'loading' && <p role="status">Predicting passes…</p>}
      {passes.kind === 'error' && (
        <p role="alert" className="status-bad">
          {passes.message}
        </p>
      )}
      {current && <PassList data={current} shown={shown} />}
    </section>
  )
}

function PassList({ data, shown }: { data: Passes; shown: Pass[] }) {
  return (
    <>
      {data.sgp4_status !== 'OK' && (
        <p role="alert" className="status-bad small">
          SGP4 reports {data.sgp4_status.toLowerCase().replaceAll('_', ' ')}
          {data.stopped_at ? ` at ${utc(data.stopped_at)}` : ''}: no passes after that.
        </p>
      )}
      {data.freshness_at_end.status !== 'current' && (
        <p className="small">
          Elements at the end of the window: <FreshnessBadge info={data.freshness_at_end} /> (predictions degrade with
          element age)
        </p>
      )}
      {shown.length === 0 ? (
        <p className="muted" data-testid="no-passes">
          No {data.passes.length ? 'visible ' : ''}passes above {data.min_elevation_deg}° in this window.
        </p>
      ) : (
        <ol className="pass-list" aria-label="Predicted passes">
          {shown.map((x) => (
            <PassRow key={x.rise.time} pass={x} twilightDeg={data.twilight_sun_elevation_deg} />
          ))}
        </ol>
      )}
      <p className="computed-note small">{data.visibility_model}</p>
    </>
  )
}

/** Why a pass is not visible, judged at its culmination. */
function notVisibleReason(pass: Pass, twilightDeg: number): string {
  if (pass.sun_elevation_at_culmination_deg >= twilightDeg) return 'sky too bright'
  if (!pass.sunlit_at_culmination) return 'in Earth shadow'
  return 'not visible'
}

function PassRow({ pass, twilightDeg }: { pass: Pass; twilightDeg: number }) {
  const time = (iso: string) => utc(iso).slice(11, 19)
  return (
    <li className={`pass ${pass.visible ? 'visible' : ''}`}>
      <div className="pass-head">
        <span className="mono">{utc(pass.rise.time).slice(0, 10)}</span>
        <span className="pass-max">max {fixed(pass.culmination.elevation_deg, 0)}°</span>
        {pass.visible ? (
          <span className="badge" style={{ color: '#58a6ff' }}>
            Visible {pass.visible_from && pass.visible_until && `${time(pass.visible_from)}–${time(pass.visible_until)}`}
          </span>
        ) : (
          <span className="muted small">{notVisibleReason(pass, twilightDeg)}</span>
        )}
      </div>
      <div className="mono small pass-times">
        <span>
          {pass.starts_before_window ? 'up at start' : 'rise'} {time(pass.rise.time)} {compass(pass.rise.azimuth_deg)}
        </span>
        <span>
          max {time(pass.culmination.time)} {compass(pass.culmination.azimuth_deg)}
        </span>
        <span>
          {pass.ends_after_window ? 'up at end' : 'set'} {time(pass.set.time)} {compass(pass.set.azimuth_deg)}
        </span>
        <span>{Math.round(pass.duration_s / 60)} min</span>
      </div>
    </li>
  )
}
