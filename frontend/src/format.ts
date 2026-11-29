/** Display formatting. Pure functions: no orbital mathematics here. */

import type { Freshness } from './api/schemas'

export function fixed(value: number | null | undefined, digits: number): string {
  return value === null || value === undefined || !Number.isFinite(value) ? '—' : value.toFixed(digits)
}

/** 45.123 → "45.123°N", -12.5 → "12.500°S". */
export function latitude(deg: number): string {
  return `${Math.abs(deg).toFixed(3)}°${deg >= 0 ? 'N' : 'S'}`
}

export function longitude(deg: number): string {
  return `${Math.abs(deg).toFixed(3)}°${deg >= 0 ? 'E' : 'W'}`
}

/** "2026-11-28 00:58:03 UTC" from an ISO string. */
export function utc(iso: string): string {
  const d = new Date(iso)
  if (Number.isNaN(d.getTime())) return '—'
  return `${d.toISOString().slice(0, 19).replace('T', ' ')} UTC`
}

/** Signed element age: "+0.96 d" (after epoch) or "−2.10 d" (before). */
export function ageDays(days: number): string {
  const sign = days >= 0 ? '+' : '−'
  return `${sign}${Math.abs(days).toFixed(2)} d`
}

export const FRESHNESS_LABEL: Record<Freshness, string> = {
  current: 'Current',
  aging: 'Aging',
  stale: 'Stale',
}

/** CSS colours shared by the badge and the globe points. */
export const FRESHNESS_COLOR: Record<Freshness, string> = {
  current: '#3fb950',
  aging: '#d29922',
  stale: '#f85149',
}
