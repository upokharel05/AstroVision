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
    '/api/v1/satellites/25544/passes': fixtures.passes,
    '/api/v1/sky': fixtures.sky,
    '/api/v1/satellites/67685': { ...fixtures.satellite, norad_id: 67685, name: 'GXIBA-1' },
    '/api/v1/satellites/67685/state': fixtures.stateDecayed,
    '/api/v1/satellites/67685/ground-track': { ...fixtures.groundTrack, norad_id: 67685 },
  })
}

describe('App', () => {
  beforeEach(() => {
    localStorage.clear()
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

  it('asks for an observer site before any observer analysis', async () => {
    render(<App />)
    expect(await screen.findByRole('form', { name: 'Observer location' })).toBeInTheDocument()
    expect(screen.queryByRole('heading', { name: 'Overhead now' })).not.toBeInTheDocument()
    const calls = vi.mocked(fetch).mock.calls.map(([u]) => String(u))
    expect(calls.some((u) => u.startsWith('/api/v1/sky'))).toBe(false)
  })

  it('validates the site, then shows the sky and passes for the selected satellite', async () => {
    const user = userEvent.setup()
    render(<App />)
    const form = await screen.findByRole('form', { name: 'Observer location' })
    await user.type(within(form).getByLabelText(/Latitude/), '95')
    await user.type(within(form).getByLabelText(/Longitude/), '-105.27')
    await user.click(within(form).getByRole('button', { name: 'Save site' }))
    expect(within(form).getByText('Latitude must be −90 to 90')).toBeInTheDocument()

    await user.clear(within(form).getByLabelText(/Latitude/))
    await user.type(within(form).getByLabelText(/Latitude/), '40.015')
    await user.click(within(form).getByRole('button', { name: 'Save site' }))
    expect(await screen.findByTestId('observer-site')).toHaveTextContent('40.015°N 105.270°W')
    expect(JSON.parse(localStorage.getItem('astrovision.observer.v1') ?? 'null')).toEqual({
      latitudeDeg: 40.015,
      longitudeDeg: -105.27,
      heightM: 0,
    })

    // Sky: the recorded evening snapshot (9 objects up, all sunlit and visible).
    expect(await screen.findByTestId('sky-summary')).toHaveTextContent('9 above the horizon · 9 sunlit and visible')
    const overhead = screen.getByRole('table', { name: 'Satellites overhead' })
    const sky = vi.mocked(fetch).mock.calls.map(([u]) => String(u)).find((u) => u.startsWith('/api/v1/sky'))
    expect(sky).toContain('lat=40.015')
    expect(sky).toContain('lon=-105.27')

    // Selecting from the sky list predicts that satellite's passes.
    await user.click(within(overhead).getAllByRole('button', { name: 'ISS (ZARYA)' })[0]!)
    const list = await screen.findByRole('list', { name: 'Predicted passes' })
    expect(within(list).getAllByRole('listitem')).toHaveLength(12)
    await user.click(screen.getByRole('checkbox', { name: /Visible only/ }))
    expect(within(list).getAllByRole('listitem')).toHaveLength(3)
    expect(within(list).getAllByText(/^Visible 00:38:26–00:43:16$/)).toHaveLength(1)
    expect(screen.getByText(/no atmospheric refraction/)).toBeInTheDocument()
  })
})
