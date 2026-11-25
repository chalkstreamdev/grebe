/*
local-engine/js/positionAdapter.mjs — XGID to the engine's bgdb_pos fields,
and the engine's results back to engine-api field names.

The XGID is decoded with the app's own decodeXgid (src/share/xgid.js), so
there is one XGID parser. bgdb_pos is in the on-roll player's numbering:
point p = 1..24 with 1 nearest that player's off, the bar separate. For
bottom on roll that is the XGID slot number; for top it is 25 − slot.

Results come back in the wire's shape (docs/engine-api.md): checker
candidates with `move`, `probabilities` (five keys), `cubelessEquity`,
`cubefulEquity` and `evalPly`; a cube result with `probabilities`,
`equities` and `verdict`. The scorer then reads local and gnubg results with
one code path. Each candidate also carries `successor`, the 26-char position
string after the play with the mover as bottom, for comparing plays by
resulting position.

Exports: posFromXgid(), probabilitiesFrom()
*/

import { decodeXgid } from './lib/share/xgid.js'
import { PLAYER, CUBE_OWNER } from './lib/parsers/constants.js'

/**
 * @param {string} xgid
 * @param {object} [options] { cubeEfficiency }: a number, or a function
 *   (position, context) → number such as cubeEfficiency.mjs cubeEfficiencyFor
 * @returns {{ pos: object, dice: Array<number>|null, context: object }}
 */
export function posFromXgid (xgid, options = {}) {
  const { position, context } = decodeXgid(xgid)
  const mover = context.turn
  const bottom = mover === PLAYER.BOTTOM
  const me = new Array(25).fill(0)
  const opp = new Array(25).fill(0)
  for (let p = 1; p <= 24; p++) {
    const slot = bottom ? p : 25 - p
    const pt = position.points[slot]
    if (pt.count === 0) continue
    if (pt.player === mover) me[p] = pt.count
    else opp[p] = pt.count
  }
  const meBarSlot = bottom ? 25 : 0
  const oppBarSlot = bottom ? 0 : 25
  const scoreMe = bottom ? context.scoreBottom : context.scoreTop
  const scoreOpp = bottom ? context.scoreTop : context.scoreBottom
  const match = context.matchLength > 0
  const pos = {
    me,
    opp,
    meBar: position.points[meBarSlot].count,
    oppBar: position.points[oppBarSlot].count,
    cubeValue: context.cubeValue,
    cubeOwner: context.cubeOwner === CUBE_OWNER.CENTER ? 0 : context.cubeOwner === mover ? 1 : -1,
    meAway: match ? context.matchLength - scoreMe : 0,
    oppAway: match ? context.matchLength - scoreOpp : 0,
    crawford: context.crawford ? 1 : 0,
    jacoby: context.jacoby ? 1 : 0,
    cubeEfficiency: typeof options.cubeEfficiency === 'function' ? options.cubeEfficiency(position, context) : options.cubeEfficiency ?? 0,
  }
  return { pos, dice: context.dice, context }
}

/** @returns {object} the wire's five-key probabilities */
export function probabilitiesFrom (p) {
  return { win: p[0], winGammon: p[1], winBackgammon: p[2], loseGammon: p[3], loseBackgammon: p[4] }
}
