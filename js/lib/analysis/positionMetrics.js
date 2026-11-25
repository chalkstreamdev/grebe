/*
analysis/positionMetrics.js — Primitives over a canonical Position.

Pure functions. No Vue, no state, no I/O. Each function reads a Position
(see parsers/position.js for the 26-slot scheme) plus a `side` ('top' or
'bottom') and returns a number, array, or boolean.

Direction conventions
---------------------
The 26-slot scheme is fixed in absolute coordinates regardless of which
side is on roll (see parsers/position.js for the diagram):
  • Bottom's home board:  points 1..6 ; outer:  7..12 ; bar at slot 25
  • Top's home board:     points 19..24; outer: 13..18; bar at slot 0
  • Bottom moves high→low; top moves low→high.

For each side this module exposes a small `sideInfo(side)` accessor with the
direction-of-play details so the classifier doesn't repeat the branching.

Exports: contactPossible, checkersBack, anchors, deepAnchors,
         advancedAnchor, homePointsMade, primeRun, blots, shotBlots,
         outerBoardMass, onBar, borneOff, allHome, combinedPipCount, pipDelta,
         sideInfo, moveHits
*/

import { PLAYER } from '../parsers/constants.js'
import { pipCount } from '../parsers/position.js'

const BOTTOM = PLAYER.BOTTOM
const TOP = PLAYER.TOP

// Per-side directional metadata. Returned by sideInfo(side).
//   barSlot     : slot that holds this side's checkers when on the bar
//   homePoints  : slot indices for this side's home board (where they bear off from)
//   outerPoints : slot indices for this side's outer board
//   oppHomePoints : slot indices for the opponent's home board (where this side's
//                   back-game / holding anchors live)
//   forward     : direction this side's checkers travel (-1 for bottom, +1 for top)
const SIDE_INFO = Object.freeze({
  [BOTTOM]: Object.freeze({
    side: BOTTOM,
    opp: TOP,
    barSlot: 25,
    offSlot: 0,
    homePoints: Object.freeze([1, 2, 3, 4, 5, 6]),
    outerPoints: Object.freeze([7, 8, 9, 10, 11, 12]),
    oppHomePoints: Object.freeze([19, 20, 21, 22, 23, 24]),
    forward: -1,
  }),
  [TOP]: Object.freeze({
    side: TOP,
    opp: BOTTOM,
    barSlot: 0,
    offSlot: 25,
    homePoints: Object.freeze([19, 20, 21, 22, 23, 24]),
    outerPoints: Object.freeze([13, 14, 15, 16, 17, 18]),
    oppHomePoints: Object.freeze([1, 2, 3, 4, 5, 6]),
    forward: 1,
  }),
})

/** @returns {object} per-side direction-of-play metadata */
export function sideInfo (side) {
  return SIDE_INFO[side]
}

function pointCount (position, slot) {
  return position.points[slot]
}

function ownCount (position, side, slot) {
  const p = position.points[slot]
  return p.player === side ? p.count : 0
}

/** @returns {boolean} */
export function contactPossible (position) {
  // No contact when each side's frontmost checker has passed the other's
  // frontmost. Frontmost-for-bottom = highest-numbered slot still holding
  // a bottom checker; frontmost-for-top = lowest-numbered slot still
  // holding a top checker. If bottom's hi < top's lo there is no possible
  // hit on either side.
  // Bar checkers count as max-distance: a bottom on slot 25 (bar) sits
  // behind every top checker, and a top on slot 0 (bar) sits behind every
  // bottom checker — so a bar checker on either side guarantees contact.
  let bottomMax = -1
  let topMin = 26
  for (let i = 0; i < 26; i++) {
    const p = position.points[i]
    if (p.count === 0) continue
    if (p.player === BOTTOM && i > bottomMax) bottomMax = i
    if (p.player === TOP && i < topMin) topMin = i
  }
  if (bottomMax < 0 || topMin >= 26) return false
  return bottomMax > topMin
}

/** @returns {number} */
export function checkersBack (position, side) {
  // Own checkers at or behind the opponent's most-advanced checker.
  // "Behind" is defined in the opponent's direction of travel: a checker is
  // behind another if the opponent must move past it.
  //
  // For side=BOTTOM (opp=TOP, opp advances toward slot 25):
  //   opp's most-advanced = MAX top slot in use; bottom's "back" checkers
  //   are at slots >= that.
  //
  // For side=TOP (opp=BOTTOM, opp advances toward slot 0):
  //   opp's most-advanced = MIN bottom slot in use; top's "back" checkers
  //   are at slots <= that.
  const info = SIDE_INFO[side]
  if (info.opp === TOP) {
    let oppMax = -1
    for (let i = 25; i >= 0; i--) {
      if (position.points[i].player === TOP && position.points[i].count > 0) { oppMax = i; break }
    }
    if (oppMax < 0) return 0
    let n = 0
    for (let i = oppMax; i <= 25; i++) {
      if (position.points[i].player === side) n += position.points[i].count
    }
    return n
  }

  // opp === BOTTOM — bottom's most-advanced = MIN bottom slot.
  let oppMin = 26
  for (let i = 0; i <= 25; i++) {
    if (position.points[i].player === BOTTOM && position.points[i].count > 0) { oppMin = i; break }
  }
  if (oppMin >= 26) return 0
  let n = 0
  for (let i = 0; i <= oppMin; i++) {
    if (position.points[i].player === side) n += position.points[i].count
  }
  return n
}

/** @returns {number[]} slot indices in opp's home where this side has ≥2 checkers */
export function anchors (position, side) {
  const info = SIDE_INFO[side]
  const out = []
  for (const slot of info.oppHomePoints) {
    if (ownCount(position, side, slot) >= 2) out.push(slot)
  }
  return out
}

/** @returns {number[]} subset of `anchors` on opp's 1/2/3-pt (deep anchors) */
export function deepAnchors (position, side) {
  // Opp's 1/2/3-pt — for bottom that's top's home 19..21 (top's 1/2/3 from top's POV);
  // for top that's bottom's home 1/2/3.
  const info = SIDE_INFO[side]
  const deep = side === BOTTOM ? [22, 23, 24] : [1, 2, 3]

  // Reasoning: opp's home is opp's bearing-off zone, indexed from opp's "1"
  // outward. For bottom (opp = top), top's 1-pt = slot 24, 2-pt = 23, 3-pt = 22.
  // For top (opp = bottom), bottom's 1/2/3-pt = slots 1/2/3.
  void info
  const out = []
  for (const slot of deep) {
    if (ownCount(position, side, slot) >= 2) out.push(slot)
  }
  return out
}

/** @returns {number | null} first slot on opp's 4-, 5-, or 6-pt with ≥2 own checkers */
export function advancedAnchor (position, side) {
  // Opp's 4-, 5-, and 6-pt — the anchors above the deep (1/2/3) band. Together
  // with deepAnchors this covers all six of the opponent's home points.
  // Bottom (opp = top): top's 4-pt = slot 21, 5-pt = slot 20, 6-pt = slot 19.
  // Top    (opp = bottom): bottom's 4-pt = slot 4, 5-pt = slot 5, 6-pt = slot 6.
  const slots = side === BOTTOM ? [21, 20, 19] : [4, 5, 6]
  for (const slot of slots) {
    if (ownCount(position, side, slot) >= 2) return slot
  }
  return null
}

/** @returns {number} count of own home-board points with ≥2 own checkers */
export function homePointsMade (position, side) {
  const info = SIDE_INFO[side]
  let n = 0
  for (const slot of info.homePoints) {
    if (ownCount(position, side, slot) >= 2) n += 1
  }
  return n
}

/** @returns {{ start: number, length: number, trapsOpp: boolean }} longest own run */
export function primeRun (position, side) {
  // Walk slots 1..24 (skip bars) and find the longest run of consecutive
  // own-made points. A "made" point has ≥2 own checkers. Returns the longest
  // run's starting slot and length, plus whether at least one opp checker
  // is currently behind the run from the run's perspective ("trapped").
  let bestStart = 0
  let bestLen = 0
  let runStart = 0
  let runLen = 0
  for (let i = 1; i <= 24; i++) {
    if (ownCount(position, side, i) >= 2) {
      if (runLen === 0) runStart = i
      runLen += 1
      if (runLen > bestLen) { bestLen = runLen; bestStart = runStart }
    } else {
      runLen = 0
    }
  }
  if (bestLen === 0) return { start: 0, length: 0, trapsOpp: false }

  // "Trapped" = the opp has at least one checker behind the prime, where
  // "behind" is in the direction the opp wants to travel. Bottom's prime
  // traps a top checker if any top checker sits at slot < bestStart.
  // Top's prime traps a bottom checker if any bottom checker sits at
  // slot > (bestStart + bestLen - 1).
  let trapsOpp = false
  if (side === BOTTOM) {
    for (let i = 0; i < bestStart; i++) {
      if (position.points[i].player === TOP && position.points[i].count > 0) { trapsOpp = true; break }
    }
  } else {
    for (let i = bestStart + bestLen; i <= 25; i++) {
      if (position.points[i].player === BOTTOM && position.points[i].count > 0) { trapsOpp = true; break }
    }
  }
  return { start: bestStart, length: bestLen, trapsOpp }
}

/** @returns {number[]} slot indices with exactly 1 own checker */
export function blots (position, side) {
  const out = []
  for (let i = 1; i <= 24; i++) {
    if (ownCount(position, side, i) === 1) out.push(i)
  }
  return out
}

/** @returns {number[]} blots within direct shot (1..6 pips) of an opp checker */
export function shotBlots (position, side) {
  const info = SIDE_INFO[side]
  const opp = info.opp
  const out = []
  for (const slot of blots(position, side)) {
    // An opp checker `dist` slots away can hit if dist ∈ 1..6 in opp's
    // direction of play. Opp moves in the -forward direction.
    // For bottom's blots (side=bottom, opp=top moves +1): opp hits from slots
    //   slot-1, slot-2, ..., slot-6 (lower-numbered).
    // For top's blots (side=top, opp=bottom moves -1): opp hits from slots
    //   slot+1, slot+2, ..., slot+6 (higher-numbered).
    let canHit = false
    if (opp === TOP) {
      for (let d = 1; d <= 6; d++) {
        const probe = slot - d
        if (probe < 1) break
        if (pointCount(position, probe).player === TOP && pointCount(position, probe).count > 0) {
          canHit = true; break
        }
      }
    } else {
      for (let d = 1; d <= 6; d++) {
        const probe = slot + d
        if (probe > 24) break
        if (pointCount(position, probe).player === BOTTOM && pointCount(position, probe).count > 0) {
          canHit = true; break
        }
      }
    }
    if (canHit) out.push(slot)
  }
  return out
}

/** @returns {number} own checkers neither in home nor behind opp's army */
export function outerBoardMass (position, side) {
  const info = SIDE_INFO[side]
  let n = 0
  for (const slot of info.outerPoints) {
    if (position.points[slot].player === side) n += position.points[slot].count
  }
  return n
}

/** @returns {number} own checkers on the bar */
export function onBar (position, side) {
  return ownCount(position, side, SIDE_INFO[side].barSlot)
}

/** @returns {boolean} every own checker is in the home board or borne off */
export function allHome (position, side) {
  // True when every own checker still on the board (or borne off) is in the
  // home band — equivalent to "0 own checkers anywhere outside the home
  // points and the off". Bar counts as "not home".
  if (onBar(position, side) > 0) return false
  for (let i = 0; i < 26; i++) {
    const p = position.points[i]
    if (p.player !== side || p.count === 0) continue
    const inHome = side === PLAYER.BOTTOM ? (i >= 1 && i <= 6) : (i >= 19 && i <= 24)
    if (!inHome) return false
  }
  return true
}

/** @returns {number} own checkers borne off */
export function borneOff (position, side) {
  return position.off?.[side] ?? 0
}

/** @returns {number} sum of pip counts across both sides */
export function combinedPipCount (position) {
  return pipCount(position, BOTTOM) + pipCount(position, TOP)
}

/** @returns {number} top's pip count minus bottom's (positive = bottom ahead) */
export function pipDelta (position) {
  return pipCount(position, TOP) - pipCount(position, BOTTOM)
}

/**
 * The opponent blots that `mover`'s move hit, derived from a single-move diff.
 * In such a diff the opponent never moves, so the only way an opp checker can
 * leave a point is by being hit — we read where the blot WAS (prev), which is
 * exact even for hit-and-run (the mover may not end up on the hit point).
 * @returns {{ count: number, slots: number[] }} hit count and the slots hit
 */
export function moveHits (prevPos, currPos, mover) {
  const opp = mover === BOTTOM ? TOP : BOTTOM
  const slots = []
  for (let i = 1; i <= 24; i++) {
    const was = prevPos.points[i]
    const now = currPos.points[i]
    if (was.player === opp && was.count === 1 && !(now.player === opp && now.count > 0)) {
      slots.push(i)
    }
  }
  return { count: slots.length, slots }
}
