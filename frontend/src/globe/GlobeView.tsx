/**
 * The 3D globe (CesiumJS). The only module that touches Cesium.
 *
 * - Imagery: Cesium's bundled Natural Earth II tiles, served locally. No Cesium ion
 *   account or token is used (Ion.defaultAccessToken is cleared so any accidental ion
 *   request fails loudly).
 * - Satellites: one GPU point per object (PointPrimitiveCollection) at the API's ITRF
 *   position. Points are moved in place when the same satellites come back, and rebuilt
 *   when the catalogue changes.
 * - Selected satellite: its Earth-fixed trajectory at true height and its ground track on
 *   the surface, as polylines through the API's ground-track points (a PolylineCollection
 *   primitive, drawn synchronously like the points). Every vertex is an API point. With
 *   depthTestAgainstTerrain off (Cesium's default), lines are drawn over the globe surface,
 *   so the ~1 km chord sag between 30 s surface samples does not hide the ground track.
 * - Observer site (when set): a separate point collection, so picking never confuses it with a
 *   satellite.
 * - requestRenderMode: frames are drawn only when something changes.
 */
import 'cesium/Build/Cesium/Widgets/widgets.css'

import {
  Cartesian3,
  Color,
  ImageryLayer,
  Ion,
  NearFarScalar,
  Material,
  type PointPrimitive,
  PointPrimitiveCollection,
  PolylineCollection,
  ScreenSpaceEventHandler,
  ScreenSpaceEventType,
  TileMapServiceImageryProvider,
  Viewer,
  buildModuleUrl,
  defined,
} from 'cesium'
import { useEffect, useRef } from 'react'

import type { Freshness, GroundTrack, Positions } from '../api/schemas'
import type { ObserverSite } from '../observer'
import { FRESHNESS_COLOR } from '../format'
import { pointsFromPositions, sameMembership } from './model'

Ion.defaultAccessToken = ''

const POINT_SIZE = 3
const SELECTED_SIZE = 9
const COLORS: Record<Freshness, Color> = {
  current: Color.fromCssColorString(FRESHNESS_COLOR.current),
  aging: Color.fromCssColorString(FRESHNESS_COLOR.aging),
  stale: Color.fromCssColorString(FRESHNESS_COLOR.stale),
}
// Shrink distant points slightly so dense regions stay readable.
const SCALE_BY_DISTANCE = new NearFarScalar(1e6, 1.4, 1e8, 0.7)
const scratch = new Cartesian3()
const TRAJECTORY_COLOR = Color.CYAN.withAlpha(0.9)
const GROUND_TRACK_COLOR = Color.YELLOW.withAlpha(0.8)
const OBSERVER_COLOR = Color.fromCssColorString('#ff7bf2')
// Within this camera distance the marker skips the depth test so coarse surface tiles never
// clip it; farther away it is depth-tested, so the Earth hides it when on the far side.
const OBSERVER_DEPTH_TEST_OFF_M = 9_000_000

interface Props {
  positions: Positions | null
  selectedId: number | null
  track: GroundTrack | null
  observer: ObserverSite | null
  onSelect: (noradId: number) => void
}

export default function GlobeView({ positions, selectedId, track, observer, onSelect }: Props) {
  const container = useRef<HTMLDivElement>(null)
  const viewerRef = useRef<Viewer | null>(null)
  const pointsRef = useRef<PointPrimitiveCollection | null>(null)
  const indexRef = useRef<{
    ids: number[]
    byId: Map<number, PointPrimitive>
    freshness: Map<number, Freshness>
  }>({ ids: [], byId: new Map(), freshness: new Map() })
  const highlighted = useRef<number | null>(null)
  const linesRef = useRef<PolylineCollection | null>(null)
  const observerRef = useRef<PointPrimitiveCollection | null>(null)
  const onSelectRef = useRef(onSelect)
  useEffect(() => {
    onSelectRef.current = onSelect
  })

  // ---- create / destroy the viewer --------------------------------------------------------
  useEffect(() => {
    if (!container.current) return
    const viewer = new Viewer(container.current, {
      baseLayer: ImageryLayer.fromProviderAsync(
        TileMapServiceImageryProvider.fromUrl(buildModuleUrl('Assets/Textures/NaturalEarthII')),
      ),
      baseLayerPicker: false,
      geocoder: false,
      homeButton: false,
      sceneModePicker: false,
      navigationHelpButton: false,
      animation: false,
      timeline: false,
      fullscreenButton: false,
      infoBox: false,
      selectionIndicator: false,
      requestRenderMode: true,
      maximumRenderTimeChange: Number.POSITIVE_INFINITY,
    })
    viewer.scene.globe.enableLighting = false
    const points = viewer.scene.primitives.add(new PointPrimitiveCollection()) as PointPrimitiveCollection
    const lines = viewer.scene.primitives.add(new PolylineCollection()) as PolylineCollection
    const site = viewer.scene.primitives.add(new PointPrimitiveCollection()) as PointPrimitiveCollection

    const handler = new ScreenSpaceEventHandler(viewer.scene.canvas)
    handler.setInputAction((click: ScreenSpaceEventHandler.PositionedEvent) => {
      const picked: unknown = viewer.scene.pick(click.position)
      if (defined(picked) && typeof picked === 'object' && picked !== null && 'id' in picked) {
        const id = (picked as { id: unknown }).id
        if (typeof id === 'number') onSelectRef.current(id)
      }
    }, ScreenSpaceEventType.LEFT_CLICK)

    viewerRef.current = viewer
    pointsRef.current = points
    linesRef.current = lines
    observerRef.current = site
    return () => {
      handler.destroy()
      viewer.destroy()
      viewerRef.current = null
      pointsRef.current = null
      indexRef.current = { ids: [], byId: new Map(), freshness: new Map() }
      highlighted.current = null
      linesRef.current = null
      observerRef.current = null
    }
  }, [])

  // ---- satellite points -------------------------------------------------------------------
  // Runs on every positions poll (~17 000 points), so it does the minimum per point: one
  // position write through a scratch vector, and a colour write only when the freshness
  // class actually changed (colours are three cached objects, not parsed per point).
  useEffect(() => {
    const viewer = viewerRef.current
    const points = pointsRef.current
    if (!viewer || !points || !positions) return
    const model = pointsFromPositions(positions)
    const index = indexRef.current
    const xyz = model.xyzMeters

    if (!sameMembership(index.ids, model.ids)) {
      points.removeAll()
      index.byId.clear()
      index.freshness.clear()
      model.ids.forEach((id, i) => {
        const p = points.add({
          id,
          position: new Cartesian3(xyz[3 * i], xyz[3 * i + 1], xyz[3 * i + 2]),
          pixelSize: POINT_SIZE,
          color: COLORS[model.freshness[i] ?? 'stale'],
          scaleByDistance: SCALE_BY_DISTANCE,
        })
        index.byId.set(id, p)
        index.freshness.set(id, model.freshness[i] ?? 'stale')
      })
      index.ids = model.ids
      highlighted.current = null // all points are new: re-apply the selection below
    } else {
      model.ids.forEach((id, i) => {
        const p = index.byId.get(id)
        if (!p) return
        scratch.x = xyz[3 * i] ?? Number.NaN
        scratch.y = xyz[3 * i + 1] ?? Number.NaN
        scratch.z = xyz[3 * i + 2] ?? Number.NaN
        p.position = scratch // the setter copies the value
        const f = model.freshness[i] ?? 'stale'
        if (index.freshness.get(id) !== f) {
          p.color = COLORS[f]
          index.freshness.set(id, f)
        }
      })
    }
    applySelection(index.byId, highlighted, selectedId)
    viewer.scene.requestRender()
  }, [positions, selectedId])

  // ---- bring a newly selected satellite into view ----------------------------------------
  // Once per selection (not on every poll), so the operator keeps control of the camera.
  const flownTo = useRef<number | null>(null)
  useEffect(() => {
    const viewer = viewerRef.current
    if (!viewer || !positions || selectedId === null || flownTo.current === selectedId) return
    const i = positions.norad_id.indexOf(selectedId)
    if (i < 0) return
    flownTo.current = selectedId
    viewer.camera.flyTo({
      // Above the sub-satellite point (API geodetic coordinates), far enough to see the orbit.
      destination: Cartesian3.fromDegrees(
        positions.longitude_deg[i] ?? 0,
        positions.latitude_deg[i] ?? 0,
        Math.max(12_000_000, (positions.height_km[i] ?? 0) * 1000 * 4),
      ),
      duration: 1.5,
    })
  }, [positions, selectedId])

  // ---- selected trajectory and ground track -----------------------------------------------
  useEffect(() => {
    const viewer = viewerRef.current
    const lines = linesRef.current
    if (!viewer || !lines) return
    lines.removeAll()
    if (track && track.norad_id === selectedId && track.points.length >= 2) {
      lines.add({
        positions: track.points.map((p) =>
          Cartesian3.fromDegrees(p.longitude_deg, p.latitude_deg, p.height_km * 1000),
        ),
        width: 2,
        material: Material.fromType('Color', { color: TRAJECTORY_COLOR }),
      })
      lines.add({
        positions: track.points.map((p) => Cartesian3.fromDegrees(p.longitude_deg, p.latitude_deg, 0)),
        width: 2,
        material: Material.fromType('Color', { color: GROUND_TRACK_COLOR }),
      })
    }
    viewer.scene.requestRender()
  }, [track, selectedId])

  // ---- observer site ----------------------------------------------------------------------
  useEffect(() => {
    const viewer = viewerRef.current
    const site = observerRef.current
    if (!viewer || !site) return
    site.removeAll()
    if (observer) {
      site.add({
        id: 'observer',
        position: Cartesian3.fromDegrees(observer.longitudeDeg, observer.latitudeDeg, observer.heightM),
        pixelSize: 10,
        color: OBSERVER_COLOR,
        outlineColor: Color.BLACK,
        outlineWidth: 2,
        disableDepthTestDistance: OBSERVER_DEPTH_TEST_OFF_M,
      })
    }
    viewer.scene.requestRender()
  }, [observer])

  return <div ref={container} className="globe" data-testid="globe" />
}

/** Highlights the selected point and restores the previous one: O(1), not a pass over all. */
function applySelection(
  byId: Map<number, PointPrimitive>,
  highlighted: { current: number | null },
  selectedId: number | null,
) {
  if (highlighted.current === selectedId) return
  const previous = highlighted.current === null ? undefined : byId.get(highlighted.current)
  if (previous) {
    previous.pixelSize = POINT_SIZE
    previous.outlineWidth = 0
  }
  const next = selectedId === null ? undefined : byId.get(selectedId)
  if (next) {
    next.pixelSize = SELECTED_SIZE
    next.outlineColor = Color.WHITE
    next.outlineWidth = 2
  }
  highlighted.current = next ? selectedId : null
}
