import type { FreshnessInfo } from '../api/schemas'
import { ageDays, FRESHNESS_COLOR, FRESHNESS_LABEL } from '../format'

/** Element-set freshness at the evaluation time, with the signed age. */
export function FreshnessBadge({ info }: { info: FreshnessInfo }) {
  return (
    <span
      className="badge"
      style={{ borderColor: FRESHNESS_COLOR[info.status], color: FRESHNESS_COLOR[info.status] }}
      title={`Element age at ${info.evaluated_at}: ${info.element_age_days.toFixed(3)} days`}
    >
      {FRESHNESS_LABEL[info.status]} · {ageDays(info.element_age_days)}
    </span>
  )
}
