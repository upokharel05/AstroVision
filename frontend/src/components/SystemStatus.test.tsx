import { render, screen } from '@testing-library/react'
import userEvent from '@testing-library/user-event'
import { describe, expect, it, vi } from 'vitest'

import { SystemStatus } from './SystemStatus'

const healthy = {
  status: 'ok',
  service: 'astrovision-api',
  version: '0.1.0',
  engine: { version: '0.1.0', self_check: 'pass', detail: null },
  server_time_utc: '2026-11-28T21:23:31.666626Z',
}

function respond(body: unknown, status = 200) {
  return new Response(JSON.stringify(body), {
    status,
    headers: { 'Content-Type': 'application/json', 'X-Request-ID': 'req-1' },
  })
}

describe('SystemStatus', () => {
  it('shows backend and engine status once loaded', async () => {
    vi.stubGlobal('fetch', vi.fn().mockResolvedValue(respond(healthy)))
    render(<SystemStatus />)
    expect(screen.getByRole('status')).toHaveTextContent('Checking backend')
    expect(await screen.findByTestId('service-status')).toHaveTextContent('OK')
    expect(screen.getByText(/C\+\+ v0\.1\.0/)).toBeInTheDocument()
    expect(screen.getByText('PASS')).toBeInTheDocument()
    expect(screen.getByText('req-1')).toBeInTheDocument()
  })

  it('shows degraded state and the engine failure detail', async () => {
    const degraded = {
      ...healthy,
      status: 'degraded',
      engine: { version: '0.1.0', self_check: 'fail', detail: 'unexpected result' },
    }
    vi.stubGlobal('fetch', vi.fn().mockResolvedValue(respond(degraded, 503)))
    render(<SystemStatus />)
    expect(await screen.findByTestId('service-status')).toHaveTextContent('DEGRADED')
    expect(screen.getByText('FAIL')).toBeInTheDocument()
    expect(screen.getByText(/unexpected result/)).toBeInTheDocument()
  })

  it('shows an alert when the backend is unreachable, and recovers on refresh', async () => {
    const fetchMock = vi
      .fn()
      .mockRejectedValueOnce(new TypeError('Failed to fetch'))
      .mockResolvedValueOnce(respond(healthy))
    vi.stubGlobal('fetch', fetchMock)
    render(<SystemStatus />)
    expect(await screen.findByRole('alert')).toHaveTextContent('Backend unreachable')

    await userEvent.click(screen.getByRole('button', { name: 'Refresh' }))
    expect(await screen.findByTestId('service-status')).toHaveTextContent('OK')
    expect(fetchMock).toHaveBeenCalledTimes(2)
  })
})
