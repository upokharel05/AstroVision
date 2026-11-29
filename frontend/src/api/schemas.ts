/**
 * Runtime schemas for the AstroVision REST API (backend/src/astrovision_api/api/schemas.py).
 *
 * Every response is validated before it reaches a component: the UI never renders fields it
 * only assumes the backend sent. Field names keep the API's units (_km, _deg, _km_s).
 */
import { z } from 'zod'

const isoDateTime = z.string().refine((s) => !Number.isNaN(Date.parse(s)), 'not an ISO date-time')

export const freshnessSchema = z.enum(['current', 'aging', 'stale'])
export type Freshness = z.infer<typeof freshnessSchema>

export const sgp4StatusSchema = z.enum([
  'OK',
  'MEAN_ECCENTRICITY_OUT_OF_RANGE',
  'MEAN_MOTION_NON_POSITIVE',
  'PERTURBED_ECCENTRICITY_OUT_OF_RANGE',
  'SEMI_LATUS_RECTUM_NEGATIVE',
  'DECAYED',
])
export type Sgp4Status = z.infer<typeof sgp4StatusSchema>

export const computedSchema = z.object({
  calculated: z.literal(true),
  method: z.string(),
  earth_orientation: z.string(),
})
export type Computed = z.infer<typeof computedSchema>

export const freshnessInfoSchema = z.object({
  evaluated_at: isoDateTime,
  element_age_days: z.number(),
  status: freshnessSchema,
})
export type FreshnessInfo = z.infer<typeof freshnessInfoSchema>

export const satelliteSummarySchema = z.object({
  norad_id: z.number().int().positive(),
  name: z.string(),
  international_designator: z.string(),
  epoch: isoDateTime,
  inclination_deg: z.number(),
  period_min: z.number().positive(),
  perigee_altitude_km: z.number(),
  apogee_altitude_km: z.number(),
  deep_space: z.boolean(),
  freshness: freshnessInfoSchema,
})
export type SatelliteSummary = z.infer<typeof satelliteSummarySchema>

export const satelliteListSchema = z.object({
  total: z.number().int().nonnegative(),
  limit: z.number().int(),
  offset: z.number().int(),
  items: z.array(satelliteSummarySchema),
})
export type SatelliteList = z.infer<typeof satelliteListSchema>

export const satelliteDetailSchema = satelliteSummarySchema.extend({
  elements: z.object({
    epoch: isoDateTime,
    mean_motion_rev_per_day: z.number(),
    eccentricity: z.number(),
    inclination_deg: z.number(),
    raan_deg: z.number(),
    arg_perigee_deg: z.number(),
    mean_anomaly_deg: z.number(),
    bstar_per_earth_radii: z.number(),
    mean_motion_dot_rev_per_day2: z.number(),
    mean_motion_ddot_rev_per_day3: z.number(),
    classification: z.string(),
    ephemeris_type: z.number().int(),
    element_set_number: z.number().int(),
    revolution_number: z.number().int(),
  }),
  mean_orbit: z.object({
    period_min: z.number(),
    semi_major_axis_km: z.number(),
    perigee_altitude_km: z.number(),
    apogee_altitude_km: z.number(),
    deep_space: z.boolean(),
    note: z.string(),
  }),
  provenance: z.object({
    provider: z.string(),
    source_group: z.string(),
    fetched_at: isoDateTime,
    content_sha256: z.string(),
  }),
  raw_omm: z.record(z.string(), z.string()),
})
export type SatelliteDetail = z.infer<typeof satelliteDetailSchema>

const vector3Schema = z.object({ x: z.number(), y: z.number(), z: z.number() })
const stateVectorSchema = z.object({ position_km: vector3Schema, velocity_km_s: vector3Schema })

export const stateSchema = z.object({
  norad_id: z.number().int(),
  time: isoDateTime,
  sgp4_status: sgp4StatusSchema,
  teme: stateVectorSchema.nullable(),
  itrf: stateVectorSchema.nullable(),
  geodetic: z
    .object({ latitude_deg: z.number(), longitude_deg: z.number(), height_km: z.number() })
    .nullable(),
  element_epoch: isoDateTime,
  freshness: freshnessInfoSchema,
  computed: computedSchema,
})
export type SatelliteState = z.infer<typeof stateSchema>

export const groundTrackSchema = z.object({
  norad_id: z.number().int(),
  start: isoDateTime,
  end: isoDateTime,
  step_s: z.number(),
  sgp4_status: sgp4StatusSchema,
  points: z.array(
    z.object({
      time: isoDateTime,
      latitude_deg: z.number(),
      longitude_deg: z.number(),
      height_km: z.number(),
    }),
  ),
  element_epoch: isoDateTime,
  freshness_at_start: freshnessInfoSchema,
  freshness_at_end: freshnessInfoSchema,
  computed: computedSchema,
})
export type GroundTrack = z.infer<typeof groundTrackSchema>

const COLUMNS = [
  'norad_id',
  'name',
  'latitude_deg',
  'longitude_deg',
  'height_km',
  'x_itrf_km',
  'y_itrf_km',
  'z_itrf_km',
  'freshness',
] as const

/** Columnar: index i of every array is the same satellite. All arrays must match `count`. */
export const positionsSchema = z
  .object({
    time: isoDateTime,
    count: z.number().int().nonnegative(),
    norad_id: z.array(z.number().int()),
    name: z.array(z.string()),
    latitude_deg: z.array(z.number()),
    longitude_deg: z.array(z.number()),
    height_km: z.array(z.number()),
    x_itrf_km: z.array(z.number()),
    y_itrf_km: z.array(z.number()),
    z_itrf_km: z.array(z.number()),
    freshness: z.array(freshnessSchema),
    failed: z.array(z.object({ norad_id: z.number().int(), sgp4_status: sgp4StatusSchema })),
    computed: computedSchema,
  })
  .refine((p) => COLUMNS.every((c) => p[c].length === p.count), {
    message: 'positions columns have inconsistent lengths',
  })
export type Positions = z.infer<typeof positionsSchema>

export const catalogStatusSchema = z.object({
  evaluated_at: isoDateTime,
  satellites: z.number().int().nonnegative(),
  freshness_counts: z.object({
    current: z.number().int(),
    aging: z.number().int(),
    stale: z.number().int(),
  }),
  latest_fetches: z.array(
    z.object({
      provider: z.string(),
      source_group: z.string(),
      outcome: z.string(),
      started_at: isoDateTime,
      finished_at: isoDateTime,
      records_received: z.number().int(),
      records_accepted: z.number().int(),
      records_rejected: z.number().int(),
      records_new: z.number().int(),
      error_message: z.string(),
    }),
  ),
})
export type CatalogStatus = z.infer<typeof catalogStatusSchema>
