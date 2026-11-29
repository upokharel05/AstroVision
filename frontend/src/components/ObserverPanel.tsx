import { useState, type FormEvent } from 'react'

import { latitude, longitude } from '../format'
import { parseSite, type ObserverSite, type SiteInput } from '../observer'

/**
 * Where the observer is. Entered by hand or taken from the browser's geolocation (only when
 * the user asks). Nothing is assumed: without a site, no observer analysis is shown.
 */
export function ObserverPanel({
  site,
  onChange,
}: {
  site: ObserverSite | null
  onChange: (site: ObserverSite | null) => void
}) {
  const [editing, setEditing] = useState(site === null)
  const [input, setInput] = useState<SiteInput>(() => toInput(site))
  const [errors, setErrors] = useState<Partial<Record<keyof SiteInput, string>>>({})
  const [geoMessage, setGeoMessage] = useState<string | null>(null)

  const submit = (event: FormEvent) => {
    event.preventDefault()
    const parsed = parseSite(input)
    if (!parsed.ok) {
      setErrors(parsed.errors)
      return
    }
    setErrors({})
    onChange(parsed.site)
    setEditing(false)
  }

  const useBrowserLocation = () => {
    if (!('geolocation' in navigator)) {
      setGeoMessage('This browser cannot share its location.')
      return
    }
    setGeoMessage('Requesting location…')
    navigator.geolocation.getCurrentPosition(
      (p) => {
        const next = {
          latitude: p.coords.latitude.toFixed(4),
          longitude: p.coords.longitude.toFixed(4),
          // Browser altitude is often absent or a different datum; keep the user's value.
          height: input.height,
        }
        setInput(next)
        setGeoMessage(`Location received (±${Math.round(p.coords.accuracy)} m). Review and save.`)
      },
      (err) => setGeoMessage(`Location unavailable: ${err.message || 'permission denied'}`),
      { enableHighAccuracy: false, timeout: 15_000, maximumAge: 600_000 },
    )
  }

  return (
    <section className="panel" aria-labelledby="observer-title">
      <header className="panel-header">
        <h2 id="observer-title">Observer</h2>
        {site && !editing && (
          <button type="button" className="link-button" onClick={() => setEditing(true)}>
            Change
          </button>
        )}
      </header>
      {site && !editing ? (
        <p className="mono" data-testid="observer-site">
          {latitude(site.latitudeDeg)} {longitude(site.longitudeDeg)} · {Math.round(site.heightM)} m
        </p>
      ) : (
        <form className="observer-form" onSubmit={submit} aria-label="Observer location" noValidate>
          <p className="muted small">Enter a site to predict passes and see what is overhead.</p>
          <Field label="Latitude (°, north +)" name="latitude" input={input} setInput={setInput} errors={errors} />
          <Field label="Longitude (°, east +)" name="longitude" input={input} setInput={setInput} errors={errors} />
          <Field label="Height above ellipsoid (m)" name="height" input={input} setInput={setInput} errors={errors} />
          <div className="form-actions">
            <button type="submit">Save site</button>
            <button type="button" onClick={useBrowserLocation}>
              Use my location
            </button>
            {site && (
              <button
                type="button"
                onClick={() => {
                  onChange(null)
                  setInput(toInput(null))
                }}
              >
                Clear
              </button>
            )}
          </div>
          {geoMessage && (
            <p className="muted small" role="status">
              {geoMessage}
            </p>
          )}
        </form>
      )}
    </section>
  )
}

function Field({
  label,
  name,
  input,
  setInput,
  errors,
}: {
  label: string
  name: keyof SiteInput
  input: SiteInput
  setInput: (next: SiteInput) => void
  errors: Partial<Record<keyof SiteInput, string>>
}) {
  const id = `observer-${name}`
  const error = errors[name]
  return (
    <label className="field" htmlFor={id}>
      <span className="small">{label}</span>
      <input
        id={id}
        inputMode="decimal"
        value={input[name]}
        aria-invalid={error ? true : undefined}
        aria-describedby={error ? `${id}-error` : undefined}
        onChange={(e) => setInput({ ...input, [name]: e.target.value })}
      />
      {error && (
        <span id={`${id}-error`} className="status-bad small">
          {error}
        </span>
      )}
    </label>
  )
}

function toInput(site: ObserverSite | null): SiteInput {
  return site
    ? { latitude: String(site.latitudeDeg), longitude: String(site.longitudeDeg), height: String(site.heightM) }
    : { latitude: '', longitude: '', height: '0' }
}
