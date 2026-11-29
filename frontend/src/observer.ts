/**
 * The observer's site for pass prediction and the sky view.
 *
 * There is no default location: until the user enters one (or allows the browser to share
 * it), the console shows no observer analysis rather than results for an invented place.
 * The choice is remembered in localStorage on this device only.
 */

export type ObserverSite = {
  latitudeDeg: number
  longitudeDeg: number
  heightM: number
}

const STORAGE_KEY = 'astrovision.observer.v1'

export type SiteInput = { latitude: string; longitude: string; height: string }

/** Validates form input against the API's limits. Returns the site or a message per field. */
export function parseSite(input: SiteInput):
  | { ok: true; site: ObserverSite }
  | { ok: false; errors: Partial<Record<keyof SiteInput, string>> } {
  const errors: Partial<Record<keyof SiteInput, string>> = {}
  const num = (text: string) => (text.trim() === '' ? Number.NaN : Number(text))
  const lat = num(input.latitude)
  const lon = num(input.longitude)
  const h = input.height.trim() === '' ? 0 : Number(input.height)
  if (!Number.isFinite(lat) || lat < -90 || lat > 90) errors.latitude = 'Latitude must be −90 to 90'
  if (!Number.isFinite(lon) || lon < -180 || lon > 180) errors.longitude = 'Longitude must be −180 to 180'
  if (!Number.isFinite(h) || h < -500 || h > 10_000) errors.height = 'Height must be −500 to 10 000 m'
  if (Object.keys(errors).length) return { ok: false, errors }
  return { ok: true, site: { latitudeDeg: lat, longitudeDeg: lon, heightM: h } }
}

export function loadSite(storage: Pick<Storage, 'getItem'> = localStorage): ObserverSite | null {
  try {
    const raw = storage.getItem(STORAGE_KEY)
    if (!raw) return null
    const v = JSON.parse(raw) as Record<string, unknown>
    const parsed = parseSite({
      latitude: String(v.latitudeDeg),
      longitude: String(v.longitudeDeg),
      height: String(v.heightM),
    })
    return parsed.ok ? parsed.site : null
  } catch {
    return null
  }
}

export function saveSite(
  site: ObserverSite | null,
  storage: Pick<Storage, 'setItem' | 'removeItem'> = localStorage,
): void {
  try {
    if (site) storage.setItem(STORAGE_KEY, JSON.stringify(site))
    else storage.removeItem(STORAGE_KEY)
  } catch {
    // storage unavailable (private mode): the site just isn't remembered
  }
}

/** Stable identity for polling keys. */
export function siteKey(site: ObserverSite): string {
  return `${site.latitudeDeg},${site.longitudeDeg},${site.heightM}`
}

/** 16-point compass name for an azimuth in degrees. */
export function compass(azimuthDeg: number): string {
  const names = ['N', 'NNE', 'NE', 'ENE', 'E', 'ESE', 'SE', 'SSE', 'S', 'SSW', 'SW', 'WSW', 'W', 'WNW', 'NW', 'NNW']
  const i = Math.round((((azimuthDeg % 360) + 360) % 360) / 22.5) % 16
  return names[i] ?? 'N'
}
