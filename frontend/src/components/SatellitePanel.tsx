import { api } from '../api/client'
import type { SatelliteDetail, SatelliteState } from '../api/schemas'
import { fixed, latitude, longitude, utc } from '../format'
import { latest, type PollState, usePolling } from '../hooks/usePolling'
import { FreshnessBadge } from './FreshnessBadge'

/**
 * Details of the selected satellite: catalogue data, mean elements and current state.
 * `detail` is polled by the parent, which also needs the orbital period for the ground track.
 */
export function SatellitePanel({
  noradId,
  detail,
}: {
  noradId: number | null
  detail: PollState<SatelliteDetail>
}) {
  const state = usePolling((signal) => api.state(noradId ?? 0, signal), 2_000, noradId)

  if (noradId === null) {
    return (
      <section className="panel" aria-labelledby="sat-title">
        <h2 id="sat-title">Selected satellite</h2>
        <p className="muted">Select a satellite on the globe or in the list.</p>
      </section>
    )
  }

  const d = latest(detail)
  const s = latest(state)
  return (
    <section className="panel" aria-labelledby="sat-title">
      <header className="panel-header">
        <h2 id="sat-title">Selected satellite</h2>
      </header>
      {detail.kind === 'loading' && <p role="status">Loading…</p>}
      {detail.kind === 'error' && (
        <p role="alert" className="status-bad">
          {detail.message}
        </p>
      )}
      {d && <Identity d={d} />}
      {s && <CurrentState s={s} />}
      {state.kind === 'error' && (
        <p role="alert" className="status-bad small">
          Live state: {state.message}
        </p>
      )}
      {d && <Elements d={d} />}
    </section>
  )
}

function Identity({ d }: { d: SatelliteDetail }) {
  return (
    <>
      <p className="sat-name" data-testid="sat-name">
        {d.name || '(unnamed)'}
      </p>
      <dl className="kv">
        <dt>NORAD ID</dt>
        <dd className="mono">{d.norad_id}</dd>
        <dt>COSPAR ID</dt>
        <dd className="mono">{d.international_designator || '—'}</dd>
        <dt>Element epoch</dt>
        <dd className="mono">{utc(d.epoch)}</dd>
        <dt>Freshness</dt>
        <dd>
          <FreshnessBadge info={d.freshness} />
        </dd>
      </dl>
    </>
  )
}

function CurrentState({ s }: { s: SatelliteState }) {
  return (
    <>
      <h3 className="subhead">Calculated position</h3>
      {s.sgp4_status !== 'OK' || !s.geodetic ? (
        <p role="alert" className="status-bad" data-testid="sgp4-status">
          No position: SGP4 reports {s.sgp4_status.replaceAll('_', ' ').toLowerCase()}.
        </p>
      ) : (
        <dl className="kv">
          <dt>Latitude</dt>
          <dd className="mono" data-testid="latitude">
            {latitude(s.geodetic.latitude_deg)}
          </dd>
          <dt>Longitude</dt>
          <dd className="mono">{longitude(s.geodetic.longitude_deg)}</dd>
          <dt>Altitude</dt>
          <dd className="mono" data-testid="altitude">
            {fixed(s.geodetic.height_km, 1)} km
          </dd>
          <dt>Time</dt>
          <dd className="mono">{utc(s.time)}</dd>
        </dl>
      )}
      <p className="computed-note">{s.computed.method}</p>
      <p className="computed-note">{s.computed.earth_orientation}.</p>
    </>
  )
}

function Elements({ d }: { d: SatelliteDetail }) {
  const e = d.elements
  const o = d.mean_orbit
  return (
    <>
      <h3 className="subhead">Mean elements (SGP4)</h3>
      <dl className="kv">
        <dt>Inclination</dt>
        <dd className="mono">{fixed(e.inclination_deg, 4)}°</dd>
        <dt>Eccentricity</dt>
        <dd className="mono">{fixed(e.eccentricity, 7)}</dd>
        <dt>Mean motion</dt>
        <dd className="mono">{fixed(e.mean_motion_rev_per_day, 8)} rev/day</dd>
        <dt>RAAN</dt>
        <dd className="mono">{fixed(e.raan_deg, 4)}°</dd>
        <dt>Arg. of perigee</dt>
        <dd className="mono">{fixed(e.arg_perigee_deg, 4)}°</dd>
        <dt>B*</dt>
        <dd className="mono">{e.bstar_per_earth_radii.toExponential(4)} /ER</dd>
        <dt>Period</dt>
        <dd className="mono" data-testid="period">
          {fixed(o.period_min, 2)} min
        </dd>
        <dt>Perigee / apogee</dt>
        <dd className="mono">
          {fixed(o.perigee_altitude_km, 0)} / {fixed(o.apogee_altitude_km, 0)} km
        </dd>
        <dt>Regime</dt>
        <dd>{o.deep_space ? 'Deep space (SDP4)' : 'Near-Earth (SGP4)'}</dd>
      </dl>
      <p className="computed-note">{o.note}</p>
      <h3 className="subhead">Provenance</h3>
      <dl className="kv">
        <dt>Source</dt>
        <dd>
          {d.provenance.provider}/{d.provenance.source_group}
        </dd>
        <dt>Fetched</dt>
        <dd className="mono">{utc(d.provenance.fetched_at)}</dd>
        <dt>SHA-256</dt>
        <dd className="mono small" title={d.provenance.content_sha256}>
          {d.provenance.content_sha256.slice(0, 16)}…
        </dd>
      </dl>
    </>
  )
}
