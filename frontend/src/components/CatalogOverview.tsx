import { api } from '../api/client'
import type { CatalogStatus } from '../api/schemas'
import { FRESHNESS_COLOR, utc } from '../format'
import { latest, usePolling } from '../hooks/usePolling'

/** Catalogue size, freshness distribution and the last fetch per provider group. */
export function CatalogOverview() {
  const state = usePolling(api.catalogStatus, 30_000, 'catalog')
  const data = latest(state)

  return (
    <section className="panel" aria-labelledby="catalog-title">
      <header className="panel-header">
        <h2 id="catalog-title">Catalogue</h2>
      </header>
      {state.kind === 'loading' && <p role="status">Loading catalogue…</p>}
      {state.kind === 'error' && (
        <p role="alert" className="status-bad">
          {state.message}
        </p>
      )}
      {data && <CatalogBody data={data} />}
    </section>
  )
}

function CatalogBody({ data }: { data: CatalogStatus }) {
  const { current, aging, stale } = data.freshness_counts
  return (
    <>
      <p className="metric">
        <span className="metric-value" data-testid="tracked-count">
          {data.satellites.toLocaleString('en-US')}
        </span>{' '}
        objects with orbital elements
      </p>
      <dl className="kv">
        <dt style={{ color: FRESHNESS_COLOR.current }}>Current</dt>
        <dd>{current.toLocaleString('en-US')}</dd>
        <dt style={{ color: FRESHNESS_COLOR.aging }}>Aging</dt>
        <dd>{aging.toLocaleString('en-US')}</dd>
        <dt style={{ color: FRESHNESS_COLOR.stale }}>Stale</dt>
        <dd>{stale.toLocaleString('en-US')}</dd>
      </dl>
      <h3 className="subhead">Last fetches</h3>
      {data.latest_fetches.length === 0 ? (
        <p className="muted">No data ingested yet. Run: uv run astrovision ingest stations</p>
      ) : (
        <ul className="fetch-list">
          {data.latest_fetches.map((f) => (
            <li key={`${f.provider}/${f.source_group}`}>
              <span className={f.outcome === 'success' ? 'status-ok' : 'status-bad'}>
                {f.outcome === 'success' ? '●' : '▲'}
              </span>{' '}
              {f.provider}/{f.source_group}{' '}
              <span className="muted">
                {utc(f.started_at)}
                {f.outcome === 'success'
                  ? ` · ${f.records_accepted}/${f.records_received} accepted`
                  : ` · ${f.error_message}`}
              </span>
            </li>
          ))}
        </ul>
      )}
    </>
  )
}
