/*
parsers/position.js — Canonical Position shape, the standard starting setup,
and the two helpers (`makePosition`, `pipCount`) needed before the board
renderer lands.

26-slot board scheme
--------------------
index 0       = top's bar
index 1..24   = playing points, numbered from the bottom player's perspective
index 25      = bottom's bar

  • Bottom's home board (where bottom bears off): points 1..6
  • Bottom's outer board:                          points 7..12
  • Top's outer board:                             points 13..18
  • Top's home board (where top bears off):        points 19..24

Bottom moves checkers from high-numbered points toward 0 (off).
Top    moves checkers from low-numbered points toward 25 (off).

Each slot is { player: 'top' | 'bottom' | null, count: number }. An empty slot
has `player: null, count: 0`. A point cannot mix players.

Pip count convention
--------------------
A checker on the bar adds 25 pips: it has to re-enter at the opponent's home
board and then traverse the full length. The starting position therefore puts
both sides on 167 — the canonical opening pip count.

Exports: STARTING_POSITION, makePosition(), applyMovesToPosition(),
annotateHits(), pipCount()
*/

import { PLAYER } from './constants.js'

function slot (player, count) {
  return { player, count }
}

function emptySlot () {
  return { player: null, count: 0 }
}

function buildStartingPoints () {
  const points = Array.from({ length: 26 }, () => emptySlot())

  // Bottom's checkers (15 total: 2 + 5 + 3 + 5)
  points[24] = slot(PLAYER.BOTTOM, 2)
  points[13] = slot(PLAYER.BOTTOM, 5)
  points[8] = slot(PLAYER.BOTTOM, 3)
  points[6] = slot(PLAYER.BOTTOM, 5)

  // Top's checkers, mirrored
  points[1] = slot(PLAYER.TOP, 2)
  points[12] = slot(PLAYER.TOP, 5)
  points[17] = slot(PLAYER.TOP, 3)
  points[19] = slot(PLAYER.TOP, 5)
  return points.map(p => Object.freeze(p))
}

export const STARTING_POSITION = Object.freeze({
  points: Object.freeze(buildStartingPoints()),
  off: Object.freeze({ top: 0, bottom: 0 }),
  turn: null,
})

/** @returns {{ points: object[], off: { top: number, bottom: number }, turn: ('top'|'bottom'|null) }} */
export function makePosition ({ points, off, turn = null } = {}) {
  const filledPoints = points
    ? points.map(p => ({ player: p.player ?? null, count: p.count ?? 0 }))
    : Array.from({ length: 26 }, () => emptySlot())
  const filledOff = { top: off?.top ?? 0, bottom: off?.bottom ?? 0 }
  return { points: filledPoints, off: filledOff, turn }
}

/*
  Sums pips for a side.

  Bar contributes 25 pips per checker (must re-enter + traverse the full board).
  An on-board checker at point `i` contributes:
    - bottom: i pips (distance to its off, index 0)
    - top:    25 - i pips (distance to its off, index 25)
  Off checkers contribute 0.
*/
/*
  Apply a list of canonical sub-moves to a position, returning the new
  position. Moves are {from, to} slot indices in the canonical 0..25
  scheme; `mover` is the player making them. Slot 0 is the off / bear-off
  target for top; slot 25 is the equivalent for bottom. Hits push the
  opposing checker to the appropriate bar. Pure: returns a new position.
*/
/** @returns {{ points: object[], off: { top: number, bottom: number }, turn: string|null }} */
export function applyMovesToPosition (position, moves, mover) {
  const points = position.points.map(p => ({ player: p.player, count: p.count }))
  const off = { top: position.off?.top ?? 0, bottom: position.off?.bottom ?? 0 }
  const opp = mover === PLAYER.BOTTOM ? PLAYER.TOP : PLAYER.BOTTOM
  const oppBar = opp === PLAYER.TOP ? 0 : 25
  for (const m of moves) {
    const src = points[m.from]
    if (src) {
      src.count -= 1
      if (src.count <= 0) { src.player = null; src.count = 0 }
    }
    if ((m.to === 0 && mover === PLAYER.BOTTOM) || (m.to === 25 && mover === PLAYER.TOP)) {
      off[mover] += 1
      continue
    }
    const dst = points[m.to]
    if (!dst) continue
    if (dst.player === opp && dst.count === 1) {
      const bar = points[oppBar]
      bar.player = opp
      bar.count = (bar.count || 0) + 1
      dst.player = mover
      dst.count = 1
    } else {
      dst.player = mover
      dst.count = (dst.count || 0) + 1
    }
  }
  return { points, off, turn: position.turn }
}

/*
  Walk through `moves` against a live copy of the position, flagging each
  sub-move's `hit` field when its destination contains exactly one opposing
  checker before the sub-move lands. Mutates the move objects in place AND
  an internal position copy (so subsequent sub-moves see the post-hit
  state). The passed `positionPoints` is treated as read-only.
*/
/** @returns {object[]} the same moves array, with `hit` flags set */
export function annotateHits (moves, positionPoints, mover) {
  if (!positionPoints || !moves.length) return moves
  const opp = mover === PLAYER.BOTTOM ? PLAYER.TOP : PLAYER.BOTTOM
  const oppBarSlot = opp === PLAYER.TOP ? 0 : 25
  const points = positionPoints.map(p => ({ player: p.player, count: p.count }))
  for (const m of moves) {
    // Source: decrement (works for bar slots too — 0 for top, 25 for bottom)
    const src = points[m.from]
    if (src) {
      src.count -= 1
      if (src.count <= 0) { src.player = null; src.count = 0 }
    }

    // Bear-off destinations (0 for bottom, 25 for top) can't be hit
    if (m.to === 0 || m.to === 25) continue
    const dst = points[m.to]
    if (dst.player === opp && dst.count === 1) {
      m.hit = true

      // Send the opp checker to its bar
      const bar = points[oppBarSlot]
      bar.player = opp
      bar.count = (bar.count || 0) + 1
      dst.player = mover
      dst.count = 1
    } else {
      dst.player = mover
      dst.count = (dst.count || 0) + 1
    }
  }
  return moves
}

/** @returns {number} */
export function pipCount (position, side) {
  let pips = 0
  for (let i = 0; i < position.points.length; i++) {
    const point = position.points[i]
    if (point.player !== side || point.count === 0) continue

    if (side === PLAYER.BOTTOM) {
      pips += i === 25 ? point.count * 25 : point.count * i
    } else {
      pips += i === 0 ? point.count * 25 : point.count * (25 - i)
    }
  }
  return pips
}
