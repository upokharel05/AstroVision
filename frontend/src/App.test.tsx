import { render, screen, within } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { beforeEach, describe, expect, it, vi } from 'vitest'

import App from './App'
import { fixtures, routeFetch } from './test/fixtures'

// The real globe needs WebGL; in jsdom a stand-in records what it was asked to draw.
vi.mock('./globe/GlobeView', () => ({
  default: (props: { positions: { count: number } | null; selectedId: number | null; onSelect: (id: number) => void }) => (
    <div data-testid="globe-stub">
      globe: {props.positions?.count ?? 0} points, selected {String(props.selectedId)}
      <button type="button" onClick={() => props.onSelect(67685)}>
        pick GXIBA-1 on globe
      </button>
    </div>
  ),
}))

function backend() {
  return routeFetch({
    '/api/v1/health': {
      status: 'ok',
      service: 'astrovision-api',
      version: '0.1.0',
      engine: { version: '0.1.0', self_check: 'pass', detail: null },
      server_time_utc: '2026-11-28T12:00:00Z',
    },
    '/api/v1/catalog/status': fixtures.catalogStatus,
    '/api/v1/positions': fixtures.positions,
    '/api/v1/satellites': (url: URL) =>
      url.searchParams.get('q') ? fixtures.satellitesSearchIss : fixtures.satellitesRecent,
    '/api/v1/satellites/25544': fixtures.satellite,
    '/api/v1/satellites/25544/state': fixtures.state,
    '/api/v1/satellites/25544/ground-track': fixtures.groundTrack,
    '/api/v1/satellites/67685': { ...fixtures.satellite, norad_id: 67685, name: 'GXIBA-1' },
    '/api/v1/satellites/67685/state': fixtures.stateDecayed,
    '/api/v1/satellites/67685/ground-track': { ...fixtures.groundTrack, norad_id: 67685 },
  })
}

describe('App', () => {
  beforeEach(() => {
    vi.stubGlobal('fetch', vi.fn(backend()))
  })

  it('shows the data notice, catalogue size and globe positions', async () => {
    render(<App />)
    expect(screen.getByRole('note')).toHaveTextContent('not live spacecraft telemetry')
    expect(await screen.findByTestId('tracked-count')).toHaveTextContent('18')
    expect(await screen.findByText(/18 positions at 12:00:00 UTC/)).toBeInTheDocument()
    expect(await screen.findByTestId('globe-stub')).toHaveTextContent('18 points, selected null')
  })

  it('lists recently updated element sets, searches, and selects a satellite', async () => {
    const user = userEvent.setup()
    render(<App />)
    const results = await screen.findByRole('list', { name: 'Search results' })
    expect(await within(results).findAllByRole('button')).toHaveLength(5)

    await user.type(screen.getByRole('searchbox', { name: 'Search satellites' }), 'ISS')
    // Typing + the 250 ms search debounce + a fetch can exceed findBy's 1 s default in jsdom.
    const zarya = await within(results).findByRole('button', { name: /ISS \(ZARYA\)/ }, { timeout: 3000 })
    await user.click(zarya)

    expect(await screen.findByTestId('sat-name')).toHaveTextContent('ISS (ZARYA)')
    expect(await screen.findByTestId('altitude')).toHaveTextContent(/^4\d\d\.\d km$/)
    expect(screen.getByTestId('period')).toHaveTextContent('92.94 min')
    expect(screen.getByText(/Calculated position, not spacecraft telemetry/)).toBeInTheDocument()
    expect(screen.getByText(/Earth orientation not applied/)).toBeInTheDocument()
    expect(screen.getByTestId('globe-stub')).toHaveTextContent('selected 25544')
  })

  it('selecting on the globe shows a decayed object without a position', async () => {
    const user = userEvent.setup()
    render(<App />)
    await user.click(await screen.findByRole('button', { name: 'pick GXIBA-1 on globe' }))
    expect(await screen.findByTestId('sgp4-status')).toHaveTextContent('SGP4 reports decayed')
    expect(screen.queryByTestId('latitude')).not.toBeInTheDocument()
  })
})
