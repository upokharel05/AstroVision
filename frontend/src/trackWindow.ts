/**
 * Ground-track request window: half an orbit back, one orbit ahead, ~450 points.
 * Only chooses times; the positions themselves come from the API.
 */
export function trackWindow(nowMs: number, periodMin: number) {
  const periodMs = periodMin * 60_000
  const start = new Date(nowMs - periodMs / 2)
  const end = new Date(nowMs + periodMs)
  const stepS = Math.max(30, Math.round((1.5 * periodMin * 60) / 450))
  return { startIso: start.toISOString(), endIso: end.toISOString(), stepS }
}
